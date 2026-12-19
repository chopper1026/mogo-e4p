/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 挂载与目录错误策略测试，不访问真实磁盘。
 * Mount and directory-error policy tests without real disk access.
 */
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "book_store.h"
#include "board_sd.h"
#include "esp_vfs_fat.h"

static bool sd_mounted;
static bool sd_invalid_present;
static bool forbid_sd;
static int mount_calls, mount_error, mkdir_error, is_directory = 1, fat_error;
static int partial_mounts, mount_cleanups;
static bool wl_mapped;
static bool blank, fail_after_wl, wl_read_failure;
static int formats;
static bool guard_ok=true, guarded;
static bool manual, fail_format, fail_remount, fail_verify;
static char probe_path[256];
static int probe_open(const char *path, int flags, ...) {
    assert(manual && guarded && !strcmp(path, "/flash/MOGOTEST.TMP"));
    if (fail_verify && flags == O_RDONLY) return -1;
    return open(probe_path, flags, 0600);
}
bool epd_flash_begin(void) { assert(!guarded); return guarded=guard_ok; }
void epd_flash_end(void) { assert(guarded); guarded=false; }
size_t wl_size(wl_handle_t h) { assert(h==7); return 1024; }
esp_err_t wl_read(wl_handle_t h, size_t off, void *out, size_t n) {
    assert(h == 7);
    if (wl_read_failure && off) return ESP_FAIL;
    memset(out, 0xff, n);
    if (!blank && off) ((char *)out)[0] = 0;
    return ESP_OK;
}
static int sd_mkdir_error;
static int file_mode = S_IFREG, file_error, unlink_error, forget_error, unlinks, forgets;
static bool sd_exists = true, flash_exists = true;
static bool legacy_dir;
static bool backup_exists;
static int backup_mode = S_IFREG, backup_unlink_error, rename_error;
static int child_dir_mode = S_IFDIR, child_dir_error;
static char forgotten[BOOK_STORE_PATH_MAX];
const char* app_settings_books_dir(void) { return "/sdcard/books"; }
static int mock_mkdir(const char* path, mode_t mode) {
    (void)mode;
    errno = sd_mkdir_error && !strncmp(path, "/sdcard/", 8) ? sd_mkdir_error : mkdir_error;
    return errno ? -1 : 0;
}
static int mock_lstat(const char* path, struct stat* out) {
    if (!strcmp(path, "/sdcard/book")) {
        if (!legacy_dir) { errno = ENOENT; return -1; }
        out->st_mode = S_IFDIR; return 0;
    }
    if (!strcmp(path, "/sdcard/books") || !strcmp(path, "/flash/books")) {
        out->st_mode = is_directory ? S_IFDIR : S_IFREG; return 0;
    }
    if (!strcmp(path, "/sdcard/books/分类") || !strcmp(path, "/sdcard/books/分类/第二层") ||
        !strcmp(path, "/sdcard/book/旧目录") || !strcmp(path, "/flash/books/子目录")) {
        bool nested_parent = !strcmp(path, "/sdcard/books/分类/第二层");
        if (nested_parent && child_dir_error) { errno = child_dir_error; return -1; }
        out->st_mode = nested_parent ? child_dir_mode : S_IFDIR; return 0;
    }
    if (strstr(path, ".rename-backup")) {
        if (!backup_exists) { errno = ENOENT; return -1; }
        out->st_mode = backup_mode; return 0;
    }
    if (file_error) { errno = file_error; return -1; }
    bool exists = !strncmp(path, "/sdcard/", 8) ? sd_exists : flash_exists;
    if (!exists) { errno = ENOENT; return -1; }
    out->st_mode = file_mode; return 0;
}
static int mock_stat(const char* path, struct stat* out) {
    int rc = mock_lstat(path, out);
    if (!rc && S_ISLNK(out->st_mode))
        out->st_mode = !strcmp(path, "/sdcard/books/分类/第二层") ? S_IFDIR : S_IFREG;
    return rc;
}
static int mock_unlink(const char* path) {
    if (!strcmp(path, "/flash/MOGOTEST.TMP")) return unlink(probe_path);
    ++unlinks;
    if (strstr(path, ".rename-backup")) {
        if (backup_unlink_error) { errno = backup_unlink_error; return -1; }
        backup_exists = false; return 0;
    }
    if (unlink_error) { errno = unlink_error; return -1; }
    if (!strncmp(path, "/sdcard/", 8)) sd_exists = false; else flash_exists = false;
    return 0;
}
static int mock_rename(const char* from, const char* to) {
    assert(strstr(from, ".rename-backup") && !strstr(to, ".rename-backup"));
    if (rename_error) { errno = rename_error; return -1; }
    assert(backup_exists); backup_exists = false; sd_exists = true; return 0;
}
esp_err_t book_progress_forget(const char* path) {
    ++forgets; strcpy(forgotten, path); return forget_error;
}
esp_err_t book_highlight_store_remove(const char* path) {
    (void)path; return ESP_OK;
}
#define open probe_open
#define mkdir mock_mkdir
#define stat(path, out) mock_stat(path, out)
#define lstat(path, out) mock_lstat(path, out)
#define unlink mock_unlink
#define rename mock_rename
#include "../main/book/book_store.c"
#undef open
#undef mkdir
#undef stat
#undef lstat
#undef unlink
#undef rename

esp_err_t board_sd_get_info(board_sd_info_t* out) {
    assert(!forbid_sd);
    memset(out, 0, sizeof(*out)); out->mounted = sd_mounted;
    out->present = sd_mounted || sd_invalid_present; return ESP_OK;
}
esp_err_t esp_vfs_fat_spiflash_mount_rw_wl(const char* path, const char* label,
    const esp_vfs_fat_mount_config_t* config, wl_handle_t* out) {
    assert(!strcmp(path, "/flash") && !strcmp(label, "storage"));
    assert(config->max_files == 4 && config->allocation_unit_size == 4096);
    if (config->format_if_mount_failed) {
        assert((blank || manual) && guarded); ++formats;
        if (manual && fail_format) { *out=7; wl_mapped=true; ++partial_mounts; return ESP_FAIL; }
        if (manual && !fail_remount) mount_error=ESP_OK;
        *out=1; return ESP_OK;
    }
    ++mount_calls;
    if (mount_error && fail_after_wl) { assert(!partial_mounts); *out = 7; wl_mapped=true; ++partial_mounts; }
    if (!mount_error) *out = 1;
    return mount_error;
}
void ff_diskio_clear_pdrv_wl(wl_handle_t handle) { assert(handle==7 && wl_mapped); wl_mapped=false; }
esp_err_t wl_unmount(wl_handle_t handle) {
    assert(!wl_mapped);
    assert(handle == 7 && partial_mounts == 1);
    --partial_mounts; ++mount_cleanups;
    return ESP_OK;
}
uint64_t board_sd_free_bytes(void) {
    assert(sd_mounted);
    return fat_error ? 0 : 4321;
}
esp_err_t esp_vfs_fat_info(const char* path, uint64_t* total, uint64_t* free_bytes) {
    assert(!strcmp(path, "/flash"));
    *total = 9999; *free_bytes = 1234; return fat_error;
}

static void test_verified_blank_mount(void) {
    assert(!book_store_flash_ready());
    forbid_sd = true;
    mount_error = ESP_FAIL;
    fail_after_wl = true;
    const int before_formats = formats, before_cleanups = mount_cleanups, before_mounts = mount_calls;

    // 后续扇区非空或读错均禁止格式化；普通数据挂载也不能初始化确认全空的卷。
    // Data or read failure in a later sector forbids formatting; ordinary mounts cannot initialize even a blank volume.
    guard_ok = false;
    assert(book_store_prepare_or_init_blank() == ESP_ERR_INVALID_STATE && mount_calls == before_mounts);
    guard_ok = true;
    blank = true; mount_error = ESP_ERR_NO_MEM;
    assert(book_store_prepare_or_init_blank() == ESP_ERR_NO_MEM && !guarded && formats == before_formats);
    mount_error = ESP_FAIL; blank = false;
    assert(book_store_prepare_or_init_blank() == ESP_FAIL && !partial_mounts);
    blank = wl_read_failure = true;
    assert(book_store_prepare_or_init_blank() == ESP_FAIL && !partial_mounts);
    wl_read_failure = false;
    assert(book_store_prepare_data() == ESP_FAIL && !partial_mounts);
    assert(!book_store_flash_ready() && formats == before_formats && mount_cleanups == before_cleanups + 4);

    assert(book_store_prepare_or_init_blank() == ESP_OK && book_store_flash_ready() && !partial_mounts);
    assert(mount_cleanups == before_cleanups + 5 && !guarded);
    guard_ok = false;
    assert(book_store_prepare_or_init_blank() == ESP_OK && book_store_prepare_data() == ESP_OK);
    assert(formats == before_formats + 1 && mount_calls == before_mounts + 5);
    forbid_sd = false;
    puts("book store: initialize blank once without shelf or SD; preserve nonblank and unreadable volumes");
}


static int chip;
void *esp_flash_default_chip = &chip;
static esp_partition_t table[] = {
    {"otadata",1,0,0xd000,0x2000,&chip,false,false}, {"phy_init",1,1,0xf000,0x1000,&chip,false,false},
    {"ota_0",0,16,0x10000,0x500000,&chip,false,false},{"ota_1",0,17,0x510000,0x500000,&chip,false,false},
    {"storage",1,129,0xa10000,0x5e8000,&chip,false,false},{"nvs",1,2,0xff8000,0x8000,&chip,false,false},
};
esp_partition_iterator_t esp_partition_find(unsigned type,unsigned subtype,const char *label) {
    assert(type==255 && subtype==255 && !label && guarded); return table;
}
esp_partition_iterator_t esp_partition_next(esp_partition_iterator_t it) { return it==table+5 ? NULL : it+1; }
const esp_partition_t *esp_partition_get(esp_partition_iterator_t it) { return it; }
void esp_partition_iterator_release(esp_partition_iterator_t it) { (void)it; }
esp_err_t esp_vfs_fat_spiflash_unmount_rw_wl(const char *path,wl_handle_t handle) {
    assert(guarded && !strcmp(path,"/flash") && handle==1); return ESP_OK;
}

static void test_manual_recovery(void) {
    char dir[] = "/tmp/mogo-recovery-XXXXXX";
    assert(mkdtemp(dir)); snprintf(probe_path,sizeof(probe_path),"%s/probe",dir);
    manual = forbid_sd = fail_after_wl = true; s_wl=WL_INVALID_HANDLE;
    mount_error=ESP_FAIL; blank=false;
    int before=formats, calls=mount_calls;
    guard_ok=false;
    assert(book_store_recover(BOOK_RECOVERY_REBUILD)==BOOK_RECOVERY_BUSY && mount_calls==calls);
    guard_ok=true;
    table[4].address+=4096;
    assert(book_store_recover(BOOK_RECOVERY_REBUILD)==BOOK_RECOVERY_LAYOUT && mount_calls==calls);
    table[4].address-=4096; table[5].address-=4096;
    assert(book_store_recover(BOOK_RECOVERY_REBUILD)==BOOK_RECOVERY_LAYOUT && mount_calls==calls);
    table[5].address+=4096; table[4].readonly=true;
    assert(book_store_recover(BOOK_RECOVERY_REBUILD)==BOOK_RECOVERY_LAYOUT && mount_calls==calls); table[4].readonly=false;
    assert(book_store_recover(BOOK_RECOVERY_CHECK)==BOOK_RECOVERY_UNMOUNTABLE && formats==before && !partial_mounts);
    assert(book_store_recover(BOOK_RECOVERY_RECHECK)==BOOK_RECOVERY_UNMOUNTABLE && formats==before);
    wl_read_failure=true;
    assert(book_store_recover(BOOK_RECOVERY_CHECK)==BOOK_RECOVERY_IO && formats==before && !partial_mounts);
    assert(book_store_recover(BOOK_RECOVERY_RECHECK)==BOOK_RECOVERY_IO && formats==before);
    assert(book_store_recover(BOOK_RECOVERY_REBUILD)==BOOK_RECOVERY_IO && formats==before && !partial_mounts);
    wl_read_failure=false; mount_error=ESP_OK;
    assert(book_store_recover(BOOK_RECOVERY_REBUILD)==BOOK_RECOVERY_READY && formats==before);
    s_wl=WL_INVALID_HANDLE; mount_error=ESP_FAIL; fail_format=true;
    assert(book_store_recover(BOOK_RECOVERY_REBUILD)==BOOK_RECOVERY_IO && formats==++before && !partial_mounts);
    fail_format=false; fail_remount=true;
    assert(book_store_recover(BOOK_RECOVERY_REBUILD)==BOOK_RECOVERY_VERIFY && formats==++before && !partial_mounts);
    fail_remount=false; fail_verify=true;
    assert(book_store_recover(BOOK_RECOVERY_REBUILD)==BOOK_RECOVERY_VERIFY && formats==++before && !book_store_flash_ready());
    assert(access(probe_path,F_OK)!=0 && !guarded); fail_verify=false; mount_error=ESP_FAIL;
    int fd=open(probe_path,O_CREAT|O_EXCL|O_WRONLY,0600); assert(fd>=0 && write(fd,"old",3)==3 && !close(fd));
    assert(book_store_recover(BOOK_RECOVERY_REBUILD)==BOOK_RECOVERY_VERIFY && formats==++before);
    char buf[3]; fd=open(probe_path,O_RDONLY); assert(fd>=0 && read(fd,buf,3)==3 && !memcmp(buf,"old",3) && !close(fd));
    assert(!unlink(probe_path)); mount_error=ESP_FAIL; unsigned revision=book_store_revision();
    assert(book_store_recover(BOOK_RECOVERY_REBUILD)==BOOK_RECOVERY_VERIFIED && formats==++before && book_store_flash_ready());
    assert(book_store_revision()==revision+1 && !guarded && !partial_mounts);
    assert(book_store_recover(BOOK_RECOVERY_REBUILD)==BOOK_RECOVERY_READY && formats==before);
    s_wl=WL_INVALID_HANDLE; mount_error=ESP_FAIL; blank=true;
    assert(book_store_recover(BOOK_RECOVERY_CHECK)==BOOK_RECOVERY_BLANK && formats==before && !partial_mounts);
    assert(book_store_recover(BOOK_RECOVERY_RECHECK)==BOOK_RECOVERY_READY && formats==++before && !rmdir(dir));
    puts("manual recovery: layout, retry, read failure, healthy race, format/remount/verification failures and success passed");
}

int main(void) {
    book_store_root_t roots[BOOK_STORE_ROOT_MAX], upload;
    int n = -1;
    assert(!book_store_flash_ready());
    assert(book_store_roots(NULL, &n) == ESP_ERR_INVALID_ARG);
    mount_error = ESP_FAIL;
    fail_after_wl = true;
    for (unsigned attempt = 0; attempt < 16; ++attempt) {
        assert(book_store_prepare_data() == ESP_FAIL);
        assert(!partial_mounts && !book_store_flash_ready());
    }
    assert(mount_cleanups == 16);
    assert(book_store_roots(roots, &n) == ESP_FAIL && n == 0);
    assert(mount_cleanups == 17 && !partial_mounts);
    fail_after_wl = false;
    assert(book_store_roots_degraded());
    sd_mounted = true;
    assert(book_store_roots(roots, &n) == ESP_OK && n == 1 && !roots[0].is_flash);
    assert(book_store_roots_degraded());
    assert(book_store_upload_root(&upload) == ESP_OK && !upload.is_flash);
    assert(!formats); blank=true; fail_after_wl=true;
    assert(book_store_existing_roots(roots,&n)!=ESP_OK && !formats && !book_store_flash_ready());
    assert(book_store_roots(roots, &n) == ESP_OK && n == 2);
    assert(formats==1); mount_error=0;
    assert(!book_store_roots_degraded());
    assert(!roots[0].is_flash && roots[1].is_flash && book_store_flash_ready());
    legacy_dir = true;
    mkdir_error=EACCES;
    assert(book_store_existing_roots(roots,&n)==ESP_OK && n==3 && formats==1);
    mkdir_error=0;
    assert(book_store_roots(roots, &n) == ESP_OK && n == 3);
    assert(!strcmp(roots[0].path, "/sdcard/book") && !strcmp(roots[1].path, "/sdcard/books") && roots[2].is_flash);
    legacy_dir = false;
    int calls = mount_calls;
    assert(book_store_roots(roots, &n) == ESP_OK && mount_calls == calls);
    sd_mkdir_error = EACCES;
    assert(book_store_roots(roots, &n) == ESP_OK && n == 1 && roots[0].is_flash && book_store_roots_degraded());
    sd_mkdir_error = 0;
    assert(book_store_roots(roots, &n) == ESP_OK && n == 2 && !book_store_roots_degraded());
    assert(book_store_file_limit(&roots[0]) == SIZE_MAX);
    assert(book_store_file_limit(&roots[1]) == 1024 * 1024);
    assert(book_store_free_bytes(&roots[1]) == 1234);
    assert(book_store_free_bytes(&roots[0]) == 4321);
    fat_error = ESP_FAIL; assert(book_store_free_bytes(&roots[0]) == 0);
    mkdir_error = EEXIST;
    assert(book_store_roots(roots, &n) == ESP_OK && n == 2);
    is_directory = 0;
    assert(book_store_roots(roots, &n) == ESP_FAIL && n == 0);
    assert(book_store_upload_root(&upload) == ESP_FAIL);
    mkdir_error = EACCES;
    assert(book_store_upload_root(&upload) == ESP_FAIL);
    mkdir_error = 0; sd_mounted = false;
    assert(book_store_roots(roots, &n) == ESP_OK && n == 1 && roots[0].is_flash);
    assert(!book_store_roots_degraded());
    assert(book_store_upload_root(&upload) == ESP_OK && upload.is_flash);
    sd_invalid_present = true;
    assert(book_store_upload_root(&upload) == ESP_ERR_INVALID_STATE && !upload.path[0]);
    assert(book_store_roots(roots, &n) == ESP_OK && n == 1 && book_store_roots_degraded());
    book_store_root_t removed_root = {.path = "/sdcard/books", .is_flash = false};
    assert(book_store_free_bytes(&removed_root) == 0);
    sd_invalid_present = false;
    // 取消由调用方不调用删除实现；以下计数从零开始。/ Cancellation is represented by no delete call; counters start at zero.
    assert(!unlinks && !forgets);
    sd_mounted = true; is_directory = 1;
    const char* path = "/sdcard/books/同名.TXT";
    bool removed = true;
    unsigned revision = book_store_revision();
    const char* invalid[] = {"/sdcard/books/../escape.txt", "/sdcard/books2/x.txt", "/sdcard/books/分类/../x.txt",
        "/sdcard/books/分类/./x.txt", "/sdcard/books/分类//x.txt", "/sdcard/books/.. /x.txt",
        "/sdcard/books/分类/", "/sdcard/books//x.txt", "/sdcard/books/分类:x/x.txt", "/sdcard/books/分类\\x/x.txt",
        "/flash/books/..\\x.epub", "/flash/books/x.bin", "/sdcard/books/", "/other/books/x.txt"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
        assert(book_store_delete(invalid[i], &removed) == ESP_ERR_INVALID_ARG && !removed);
    }
    const char* nested = "/sdcard/books/分类/第二层/同名.TXT";
    child_dir_mode = S_IFLNK;
    assert(book_store_delete(nested, &removed) == ESP_ERR_INVALID_ARG && !removed);
    child_dir_mode = S_IFREG;
    assert(book_store_delete(nested, &removed) == ESP_ERR_INVALID_ARG && !removed);
    child_dir_mode = S_IFDIR;
    child_dir_error = ENOENT;
    assert(book_store_delete(nested, &removed) == ESP_ERR_INVALID_STATE && !removed);
    child_dir_error = EIO;
    assert(book_store_delete(nested, &removed) == ESP_FAIL && !removed);
    child_dir_error = 0;
    assert(!unlinks && !forgets);
    file_mode = S_IFDIR;
    assert(book_store_delete(path, &removed) != ESP_OK && !removed);
    file_mode = S_IFLNK;
    assert(book_store_delete(path, &removed) != ESP_OK && !removed);
    file_mode = S_IFREG; file_error = EACCES;
    assert(book_store_delete(path, &removed) != ESP_OK && !removed);
    file_error = 0; unlink_error = EACCES;
    assert(book_store_delete(path, &removed) != ESP_OK && !removed && !forgets && sd_exists);
    unlink_error = 0; forget_error = ESP_FAIL;
    assert(book_store_delete(path, &removed) == ESP_FAIL && removed && !sd_exists && flash_exists);
    assert(forgets == 1 && !strcmp(forgotten, path));
    int prior_unlinks = unlinks;
    forget_error = 0;
    assert(book_store_delete(path, &removed) == ESP_OK && removed && unlinks == prior_unlinks && forgets == 2);
    assert(book_store_delete("/flash/books/同名.epub", &removed) == ESP_OK && removed && !flash_exists);
    assert(!strcmp(forgotten, "/flash/books/同名.epub"));
    assert(book_store_revision() == revision);
    // 子目录与旧根沿用原来的覆盖恢复和进度清理。/ Nested paths and the legacy root retain backup recovery and progress cleanup.
    sd_exists = false; backup_exists = true;
    assert(book_store_delete(nested, &removed) == ESP_OK && removed && !sd_exists && !backup_exists);
    assert(!strcmp(forgotten, nested));
    legacy_dir = sd_exists = true;
    assert(book_store_delete("/sdcard/book/旧目录/同名.epub", &removed) == ESP_OK && removed && !sd_exists);
    assert(!strcmp(forgotten, "/sdcard/book/旧目录/同名.epub"));
    legacy_dir = false; flash_exists = true;
    assert(book_store_delete("/flash/books/子目录/同名.mobi", &removed) == ESP_OK && removed && !flash_exists);
    assert(!strcmp(forgotten, "/flash/books/子目录/同名.mobi"));
    // 模拟下次启动恢复条件：删除成功不得留可复活的备份。/ Successful deletion must leave no backup eligible for startup restoration.
    sd_exists = backup_exists = true;
    backup_unlink_error = EACCES;
    int previous_forgets = forgets;
    assert(book_store_delete(path, &removed) == ESP_FAIL && !removed && sd_exists && backup_exists && forgets == previous_forgets);
    backup_unlink_error = 0;
    assert(book_store_delete(path, &removed) == ESP_OK && removed && !sd_exists && !backup_exists);
    backup_exists = true; rename_error = EACCES;
    assert(book_store_delete(path, &removed) == ESP_FAIL && !removed && !sd_exists && backup_exists);
    rename_error = 0; unlink_error = EACCES;
    assert(book_store_delete(path, &removed) == ESP_FAIL && !removed && sd_exists && !backup_exists);
    unlink_error = 0;
    assert(book_store_delete(path, &removed) == ESP_OK && removed && !sd_exists && !backup_exists);
    backup_exists = true;
    assert(book_store_delete(path, &removed) == ESP_OK && removed && !sd_exists && !backup_exists);
    sd_exists = backup_exists = true; backup_mode = S_IFLNK;
    assert(book_store_delete(path, &removed) == ESP_ERR_INVALID_ARG && !removed && sd_exists && backup_exists);
    backup_mode = S_IFDIR;
    assert(book_store_delete(path, &removed) == ESP_ERR_INVALID_ARG && !removed && sd_exists && backup_exists);
    backup_exists = false; backup_mode = S_IFREG;
    char long_path[BOOK_STORE_PATH_MAX];
    strcpy(long_path, "/sdcard/books/");
    memset(long_path + 14, 'x', 251);
    strcpy(long_path + 265, ".txt");
    sd_exists = true;
    assert(book_store_delete(long_path, &removed) == ESP_OK && removed && !strcmp(forgotten, long_path));
    memset(long_path + 14, 'x', 252);
    strcpy(long_path + 266, ".txt");
    assert(book_store_delete(long_path, &removed) == ESP_ERR_INVALID_ARG && !removed);
    sd_mounted = false;
    assert(book_store_delete(path, &removed) == ESP_ERR_INVALID_STATE && !removed);
    s_wl = WL_INVALID_HANDLE;
    assert(book_store_delete("/flash/books/同名.epub", &removed) == ESP_ERR_INVALID_STATE && !removed);
    assert(book_store_delete(NULL, &removed) == ESP_ERR_INVALID_ARG && !removed);
    assert(book_store_delete(path, NULL) == ESP_ERR_INVALID_ARG);
    puts("book store: mount fallback, precedence, capacity, lazy init and directory errors passed");
    puts("book delete: nested roots, path bounds, symlinks, unlink failure, partial cleanup, retry and root isolation passed");
    test_verified_blank_mount();
    test_manual_recovery();
}
