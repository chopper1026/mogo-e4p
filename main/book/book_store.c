/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 书目录、内置卷准备与 FAT 容量查询，不访问界面。
 * Book directories, internal volume preparation and FAT capacity queries, without UI dependencies.
 *
 * 冻结：不格式化 TF 卡。书库、手账、配置导出、校验且确认的恢复或手动复检可初始化全空机内卷；
 * 必须读完整个逻辑卷并确认全为擦除态。自动路径遇到已有数据或读错时禁止格式化；其余数据入口只挂载已有卷。
 * Frozen: library setup, journal loading, backup export, validated confirmed restore or a manual recheck may initialize
 * a fully verified erased internal volume. Never automatically format nonblank or unreadable media; never format SD.
 * 决策变更：迁移后可能留下非空但无法挂载的卷。用户要求入口常驻，独立确认页点按确认即可，不再要求长按。
 * 手动重建仍限于匹配产品布局、加锁复检并完整读通后仍不可挂载的 storage；不重建可挂载卷、不原始擦除、不改其他分区。
 * Decision change: migration may leave nonblank, unmountable volumes. Keep recovery visible and require a tap on
 * the separate confirmation page instead of a hold. Under lock, rebuild only fully readable, still unmountable
 * storage on the verified product layout; never rebuild mountable volumes, raw erase, or touch other partitions.
 * 决策变更：整擦后手账及配置备份也必须可用，不能依赖先扫描书架。
 * Decision change: after a chip erase, journaling and backup must work without a prior shelf scan.
 * 用户修订：启动后可自动检查并提示确认；检查阶段不得格式化，不把全空卷或读错当成可重建故障。
 * User revision: a post-boot check may offer confirmation. It must not format or treat blank/unreadable media as eligible.
 * 冻结：有卡但挂载失效时不把上传静默切换到内置存储；拔卡不复用旧容量。
 * Frozen: present but invalid media must not silently redirect uploads to flash; never reuse removed-card capacity.
 * 冻结：书架已列出子目录书籍，确认后仅删已挂载书根内含子目录的普通书籍文件；拒绝越界、目录与链接。
 * 文件与进度部分失败必须返回，不通知 UI 版本。
 * Frozen: shelf scans include subdirectories, so confirmed deletion accepts regular book files below mounted book roots.
 * Reject escapes, directories and links; report partial failures without notifying UI revision.
 * 冻结：删除前清除同名普通覆盖备份；仅有备份时先恢复，失败保留可恢复的原书。
 * Frozen: clear a matching regular replacement backup before deletion; restore backup-only books first and preserve recovery on failure.
 */
#include "book_store.h"
#include "book_progress.h"
#include "book_highlight_store.h"
#include "settings.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "epdiy.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "esp_partition.h"
#include "esp_flash.h"
#include "board_sd.h"
#include "diskio_wl.h"
#include "wear_levelling.h"

static const char* TAG = "book_store";
static pthread_mutex_t mount_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic wl_handle_t s_wl = WL_INVALID_HANDLE;
static unsigned s_revision;
static bool s_roots_degraded;

void book_store_notify_changed(void) { ++s_revision; }
unsigned book_store_revision(void) { return s_revision; }
bool book_store_roots_degraded(void) { return s_roots_degraded; }

static esp_err_t ensure_dir(const char* path) {
    if (mkdir(path, 0777) == 0) return ESP_OK;
    if (errno == EEXIST) {
        struct stat st;
        if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) return ESP_OK;
    }
    ESP_LOGW(TAG, "book directory unavailable: %s (%d)", path, errno);
    return ESP_FAIL;
}

static bool sd_ready(void) {
    board_sd_info_t info = {0};
    board_sd_get_info(&info);
    return info.present && info.mounted;
}

static bool erased_volume(wl_handle_t h) {
    uint8_t bytes[512];
    size_t size = wl_size(h);
    if (!size || size % sizeof(bytes)) return false;
    for (size_t off=0; off<size; off+=sizeof(bytes)) {
        if (wl_read(h,off,bytes,sizeof(bytes))!=ESP_OK) return false;
        for (size_t i=0; i<sizeof(bytes); ++i) if (bytes[i]!=0xff) return false;
    }
    return true;
}
// IDF 6.1 挂载失败已注销 FAT 驱动，但未清理盘号与 WL 句柄的映射；复用前清除旧映射。
// IDF 6.1 unregisters the FAT driver on failure but retains the drive-to-WL mapping; clear it before handle reuse.
static esp_err_t release_failed_mount(wl_handle_t handle) {
    ff_diskio_clear_pdrv_wl(handle);
    return wl_unmount(handle);
}
static esp_err_t mount_flash(bool initialize_blank) {
    pthread_mutex_lock(&mount_lock);
    esp_err_t err=ESP_OK;
    if (!book_store_flash_ready()) {
        esp_vfs_fat_mount_config_t config = {.format_if_mount_failed=false, .max_files=4, .allocation_unit_size=4096};
        for (;;) {
            wl_handle_t handle=WL_INVALID_HANDLE;
            err=esp_vfs_fat_spiflash_mount_rw_wl("/flash","storage",&config,&handle);
            if (err==ESP_OK) { s_wl=handle; break; }
            if (handle==WL_INVALID_HANDLE) break;
            // 失败后先检查已取得的逻辑卷，再释放 WL；有任何数据或读错均不重试格式化。
            // Check the acquired logical volume before releasing WL; any data or read error forbids formatting.
            bool blank=initialize_blank && err==ESP_FAIL && !config.format_if_mount_failed && erased_volume(handle);
            esp_err_t cleanup=release_failed_mount(handle);
            if (cleanup!=ESP_OK) { ESP_LOGW(TAG,"failed mount cleanup: %s",esp_err_to_name(cleanup)); break; }
            if (!blank) break;
            config.format_if_mount_failed=true;
        }
    }
    pthread_mutex_unlock(&mount_lock);
    return err;
}

static esp_err_t flash_root(book_store_root_t* out) {
    if (!book_store_flash_ready()) {
        esp_err_t err = book_store_prepare_or_init_blank();
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "flash mount: %s", esp_err_to_name(err));
            return err;
        }
    }
    esp_err_t err = ensure_dir("/flash/books");
    if (err == ESP_OK) *out = (book_store_root_t){.path = "/flash/books", .is_flash = true};
    return err;
}

esp_err_t book_store_roots(book_store_root_t out[BOOK_STORE_ROOT_MAX], int* n) {
    if (out == NULL || n == NULL) return ESP_ERR_INVALID_ARG;
    *n = 0;
    s_roots_degraded = false;
    memset(out, 0, sizeof(*out) * BOOK_STORE_ROOT_MAX);
    if (sd_ready()) {
        // Also show books already copied to a singular `book` directory.
        struct stat legacy;
        if (!strcmp(app_settings_books_dir(), "/sdcard/books") && stat("/sdcard/book", &legacy) == 0 && S_ISDIR(legacy.st_mode))
            out[(*n)++] = (book_store_root_t){.path = "/sdcard/book", .is_flash = false};
        if (ensure_dir(app_settings_books_dir()) == ESP_OK)
            snprintf(out[(*n)++].path, sizeof(out[0].path), "%s", app_settings_books_dir());
        else s_roots_degraded = true;
    } else {
        board_sd_info_t info = {0};
        board_sd_get_info(&info);
        if (info.present) s_roots_degraded = true;
    }
    esp_err_t err = flash_root(&out[*n]);
    if (err == ESP_OK) ++*n;
    else s_roots_degraded = true;
    return *n > 0 ? ESP_OK : err;
}

static esp_err_t append_existing_root(book_store_root_t* roots, int* n, const char* path, bool flash) {
    struct stat st;
    if (stat(path, &st)) return errno == ENOENT ? ESP_OK : ESP_FAIL;
    if (!S_ISDIR(st.st_mode) || strlen(path) >= sizeof(roots[0].path)) return ESP_ERR_INVALID_STATE;
    strcpy(roots[*n].path, path);
    roots[(*n)++].is_flash = flash;
    return ESP_OK;
}

esp_err_t book_store_existing_roots(book_store_root_t out[BOOK_STORE_ROOT_MAX], int* n) {
    if (!out || !n) return ESP_ERR_INVALID_ARG;
    *n = 0;
    board_sd_info_t sd = {0};
    board_sd_get_info(&sd);
    if (sd.present && !sd.mounted) return ESP_ERR_INVALID_STATE;
    if (!book_store_flash_ready()) {
        if (!epd_flash_begin()) return ESP_ERR_INVALID_STATE;
        esp_err_t e = book_store_prepare_data();
        epd_flash_end();
        if (e != ESP_OK) return e;
    }
    esp_err_t e = ESP_OK;
    if (sd.present && sd.mounted) {
        const char* path = app_settings_books_dir();
        if (!strcmp(path, "/sdcard/books")) e = append_existing_root(out, n, "/sdcard/book", false);
        if (e == ESP_OK) e = append_existing_root(out, n, path, false);
    }
    return e == ESP_OK ? append_existing_root(out, n, "/flash/books", true) : e;
}

esp_err_t book_store_upload_root(book_store_root_t* out) {
    if (out == NULL) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    if (!sd_ready()) {
        board_sd_info_t info = {0};
        board_sd_get_info(&info);
        // 有卡但挂载失效时让用户显式重挂，不能悄悄改写内置目录。
        // Present but invalid media requires an explicit remount, not silent flash redirection.
        if (info.present) return ESP_ERR_INVALID_STATE;
        return flash_root(out);
    }
    esp_err_t err = ensure_dir(app_settings_books_dir());
    if (err == ESP_OK) snprintf(out->path, sizeof(out->path), "%s", app_settings_books_dir());
    return err;
}

size_t book_store_file_limit(const book_store_root_t* root) {
    if (root == NULL) return 0;
    return root->is_flash ? BOOK_STORE_FLASH_FILE_MAX : SIZE_MAX;
}

uint64_t book_store_free_bytes(const book_store_root_t* root) {
    if (root == NULL) return 0;
    if (!root->is_flash && !sd_ready()) return 0;
    uint64_t total = 0, free_bytes = 0;
    esp_err_t err = esp_vfs_fat_info(root->is_flash ? "/flash" : "/sdcard", &total, &free_bytes);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "FAT capacity: %s", esp_err_to_name(err));
        return 0;
    }
    return free_bytes;
}

bool book_store_flash_ready(void) {
    return s_wl != WL_INVALID_HANDLE;
}

esp_err_t book_store_prepare_data(void) {
    if (book_store_flash_ready()) return ESP_OK;
    return mount_flash(false);
}

esp_err_t book_store_prepare_or_init_blank(void) {
    if (book_store_flash_ready()) return ESP_OK;
    // WL 首挂也可能写入；先拿屏幕供电锁，再拿挂载锁，已挂载时不打断刷新。
    // Even the first WL mount may write; take the power guard before the mount lock, never for an already mounted volume.
    if (!epd_flash_begin()) return ESP_ERR_INVALID_STATE;
    esp_err_t err = mount_flash(true);
    epd_flash_end();
    return err;
}

/* ---- 手动恢复机内卷 / Explicit internal volume recovery ---- */

// 与产品分区表逐项比对，拒绝缺项、重叠替身、重复名称、额外分区或不同芯片。
// Match the product table exactly; reject omissions, aliases, duplicate names, extra partitions and other chips.
static bool recovery_layout_ok(void) {
    static const struct { const char *name; unsigned type, subtype, address, size; } expected[] = {
        {"otadata", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA, 0xd000, 0x2000},
        {"phy_init", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_PHY, 0xf000, 0x1000},
        {"ota_0", ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, 0x10000, 0x500000},
        {"ota_1", ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, 0x510000, 0x500000},
        {"storage", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, 0xa10000, 0x5e8000},
        {"nvs", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, 0xff8000, 0x8000},
    };
    const unsigned count = sizeof(expected) / sizeof(expected[0]);
    unsigned seen = 0;
    esp_partition_iterator_t it = esp_partition_find(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, NULL);
    while (it) {
        const esp_partition_t *p = esp_partition_get(it);
        unsigned i = 0;
        while (i < count && strcmp(p->label, expected[i].name)) ++i;
        if (i == count || (seen & (1u << i)) || p->flash_chip != esp_flash_default_chip ||
            p->type != expected[i].type || p->subtype != expected[i].subtype ||
            p->address != expected[i].address || p->size != expected[i].size ||
            (p->subtype == ESP_PARTITION_SUBTYPE_DATA_FAT && (p->readonly || p->encrypted))) {
            esp_partition_iterator_release(it);
            return false;
        }
        seen |= 1u << i;
        it = esp_partition_next(it);
    }
    return seen == (1u << count) - 1;
}

// 判空逻辑可以遇非空提前退出；手动重建则必须读到最后一个扇区，以免掩盖硬件读错。
// Unlike a blank check, destructive recovery must read through the last sector to catch media errors.
static bool recovery_inspect(wl_handle_t handle, bool *blank) {
    *blank = true;
    uint8_t bytes[512];
    size_t size = wl_size(handle);
    if (!size || size % sizeof(bytes)) return false;
    for (size_t off = 0; off < size; off += sizeof(bytes)) {
        if (wl_read(handle, off, bytes, sizeof(bytes)) != ESP_OK) {
            ESP_LOGW(TAG, "storage recovery: read failed at %lu", (unsigned long)off);
            return false;
        }
        if (*blank) {
            for (size_t i = 0; i < sizeof(bytes); ++i) if (bytes[i] != 0xff) { *blank = false; break; }
        }
    }
    return true;
}

static bool recovery_verify_file(const char *path) {
    static const char sample[] = "mogo storage check";
    char actual[sizeof(sample) + 1];
    int fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
    if (fd < 0) return false;
    bool ok = write(fd, sample, sizeof(sample)) == sizeof(sample) && fsync(fd) == 0;
    if (close(fd) != 0) ok = false;
    if (ok) {
        fd = open(path, O_RDONLY);
        ok = fd >= 0 && read(fd, actual, sizeof(actual)) == sizeof(sample) && !memcmp(actual, sample, sizeof(sample));
        if (fd >= 0 && close(fd) != 0) ok = false;
    }
    return unlink(path) == 0 && ok;
}

book_recovery_result_t book_store_recover(book_recovery_action_t action) {
    if (action != BOOK_RECOVERY_CHECK && action != BOOK_RECOVERY_RECHECK && action != BOOK_RECOVERY_REBUILD) return BOOK_RECOVERY_IO;
    if (book_store_flash_ready()) return BOOK_RECOVERY_READY;
    if (!epd_flash_begin()) return BOOK_RECOVERY_BUSY;
    pthread_mutex_lock(&mount_lock);
    book_recovery_result_t result = BOOK_RECOVERY_READY;
    const char *stage = "layout";
    if (book_store_flash_ready()) goto done;
    if (!recovery_layout_ok()) { result = BOOK_RECOVERY_LAYOUT; goto done; }
    esp_vfs_fat_mount_config_t cfg = {.max_files=4, .allocation_unit_size=4096};
    wl_handle_t handle = WL_INVALID_HANDLE;
    stage = "probe";
    esp_err_t err = esp_vfs_fat_spiflash_mount_rw_wl("/flash", "storage", &cfg, &handle);
    if (err == ESP_OK) { s_wl = handle; goto done; }
    result = BOOK_RECOVERY_IO;
    if (handle == WL_INVALID_HANDLE) goto done;
    stage = "inspect";
    bool blank = false;
    bool eligible = err == ESP_FAIL && recovery_inspect(handle, &blank);
    if (release_failed_mount(handle) != ESP_OK) { stage = "release"; goto done; }
    if (!eligible) goto done;
    if (action == BOOK_RECOVERY_CHECK || (action == BOOK_RECOVERY_RECHECK && !blank)) {
        result = blank ? BOOK_RECOVERY_BLANK : BOOK_RECOVERY_UNMOUNTABLE;
        goto done;
    }

    // IDF 仅在 FAT 仍无法挂载时建卷；保持同一把锁，验证成功前不公布句柄。
    // IDF formats only if FAT still cannot mount; hold the lock and publish no handle until verified.
    stage = "format";
    cfg.format_if_mount_failed = true;
    handle = WL_INVALID_HANDLE;
    err = esp_vfs_fat_spiflash_mount_rw_wl("/flash", "storage", &cfg, &handle);
    if (err != ESP_OK) {
        if (handle != WL_INVALID_HANDLE) (void)release_failed_mount(handle);
        goto done;
    }
    result = BOOK_RECOVERY_VERIFY;
    stage = "remount";
    if (esp_vfs_fat_spiflash_unmount_rw_wl("/flash", handle) != ESP_OK) goto done;
    cfg.format_if_mount_failed = false;
    handle = WL_INVALID_HANDLE;
    err = esp_vfs_fat_spiflash_mount_rw_wl("/flash", "storage", &cfg, &handle);
    if (err != ESP_OK) {
        if (handle != WL_INVALID_HANDLE) (void)release_failed_mount(handle);
        goto done;
    }
    stage = "verify";
    if (!recovery_verify_file("/flash/MOGOTEST.TMP")) {
        (void)esp_vfs_fat_spiflash_unmount_rw_wl("/flash", handle);
        goto done;
    }
    s_wl = handle;
    book_store_notify_changed();
    result = action == BOOK_RECOVERY_REBUILD ? BOOK_RECOVERY_VERIFIED : BOOK_RECOVERY_READY;
done:
    if (result != BOOK_RECOVERY_READY && result != BOOK_RECOVERY_BLANK) ESP_LOGW(TAG, "storage recovery: %s result=%d", stage, (int)result);
    pthread_mutex_unlock(&mount_lock);
    epd_flash_end();
    return result;
}

static int delete_stat(const char* path, struct stat* st) {
    // FAT 不支持符号链接；宿主逐级用 lstat 拒绝链接。/ FAT has no symlinks; use lstat at each level on hosts.
#ifdef ESP_PLATFORM
    return stat(path, st);
#else
    return lstat(path, st);
#endif
}

static bool delete_component_valid(const char* part, size_t len) {
    // FAT 会折叠段尾点号和空格；只接受无歧义的路径。/ FAT trims trailing dots and spaces; require unambiguous paths.
    if (!len || len > 255 || part[len - 1] == '.' || part[len - 1] == ' ') return false;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)part[i];
        if (c < 32 || c == 127 || c == '\\' || c == ':') return false;
    }
    return true;
}

static esp_err_t delete_io_error(const char* stage, int error) {
    ESP_LOGW(TAG, "[DIAG/SHELF] delete stage=%s errno=%d", stage, error);
    return ESP_FAIL;
}

esp_err_t book_store_delete(const char* path, bool* removed) {
    if (!removed) return ESP_ERR_INVALID_ARG;
    *removed = false;
    if (!path || strnlen(path, BOOK_STORE_PATH_MAX) >= BOOK_STORE_PATH_MAX) return ESP_ERR_INVALID_ARG;
    const char* root;
    const char* name;
    size_t selected_len = strlen(app_settings_books_dir());
    if (!strncmp(path, app_settings_books_dir(), selected_len) && path[selected_len] == '/') {
        root = app_settings_books_dir(); name = path + selected_len + 1;
        if (!sd_ready()) return ESP_ERR_INVALID_STATE;
    } else if (!strcmp(app_settings_books_dir(), "/sdcard/books") && !strncmp(path, "/sdcard/book/", 13)) {
        root = "/sdcard/book"; name = path + 13;
        if (!sd_ready()) return ESP_ERR_INVALID_STATE;
    } else if (!strncmp(path, "/flash/books/", 13)) {
        root = "/flash/books"; name = path + 13;
        if (!book_store_flash_ready()) return ESP_ERR_INVALID_STATE;
    } else return ESP_ERR_INVALID_ARG;
    const char* relative = name;
    const char* slash;
    while ((slash = strchr(name, '/')) != NULL) {
        if (!delete_component_valid(name, (size_t)(slash - name))) return ESP_ERR_INVALID_ARG;
        name = slash + 1;
    }
    size_t len = strlen(name);
    if (!delete_component_valid(name, len)) return ESP_ERR_INVALID_ARG;
    const char* ext = strrchr(name, '.');
    if (!ext || (strcasecmp(ext, ".txt") && strcasecmp(ext, ".epub") && strcasecmp(ext, ".mobi") && strcasecmp(ext, ".azw3"))) return ESP_ERR_INVALID_ARG;
    struct stat st;
    if (delete_stat(root, &st) != 0) {
        if (errno == ENOENT) return ESP_ERR_INVALID_STATE;
        return delete_io_error("root_stat", errno);
    }
    if (!S_ISDIR(st.st_mode)) return ESP_ERR_INVALID_STATE;
    if (relative != name) {
        char parent[BOOK_STORE_PATH_MAX];
        for (slash = strchr(relative, '/'); slash; slash = strchr(slash + 1, '/')) {
            size_t prefix = (size_t)(slash - path);
            memcpy(parent, path, prefix);
            parent[prefix] = '\0';
            if (delete_stat(parent, &st) != 0) {
                if (errno == ENOENT) return ESP_ERR_INVALID_STATE;
                return delete_io_error("parent_stat", errno);
            }
            if (!S_ISDIR(st.st_mode)) return ESP_ERR_INVALID_ARG;
        }
    }
    int result = delete_stat(path, &st);
    bool exists = result == 0;
    if (!exists && errno != ENOENT) return delete_io_error("file_stat", errno);
    if (exists && !S_ISREG(st.st_mode)) return ESP_ERR_INVALID_ARG;
    // 显式删除也处理覆盖备份，避免下次传书启动恢复已删图书。
    // Explicit deletion handles replacement backups so transfer startup cannot resurrect deleted books.
    const char suffix[] = ".rename-backup";
    if (len + sizeof(suffix) - 1 <= 255) {
        char backup[BOOK_STORE_PATH_MAX + sizeof(suffix)];
        snprintf(backup, sizeof(backup), "%s%s", path, suffix);
        result = delete_stat(backup, &st);
        if (result != 0) {
            if (errno != ENOENT) return delete_io_error("backup_stat", errno);
        } else {
            if (!S_ISREG(st.st_mode)) return ESP_ERR_INVALID_ARG;
            if (exists) {
                if (unlink(backup) != 0 && errno != ENOENT) return delete_io_error("backup_unlink", errno);
            } else {
                // 未完成覆盖先恢复旧书；后续删除失败时仍保留可见原书。
                // Restore an interrupted replacement first, keeping the old book visible if deletion fails.
                if (rename(backup, path) != 0) return delete_io_error("backup_restore", errno);
                exists = true;
            }
        }
    }
    if (exists) {
        if (unlink(path) != 0 && errno != ENOENT) return delete_io_error("file_unlink", errno);
    }
    *removed = true;
    (void)book_highlight_store_remove(path);
    return book_progress_forget(path);
}
