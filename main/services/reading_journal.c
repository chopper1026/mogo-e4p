/*
 * SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * 中文：TF卡多月阅读统计与单书归档服务；支持旧机内KJR1/KJR2无损迁移、原子落盘与拔卡交接。
 * English: TF-card multi-month reading statistics and per-book archive service with lossless KJR1/KJR2 migration, atomic saves and media handoff.
 */
#include "reading_journal.h"
#include "reader_writer.h"
#include "../time/device_zone.h"
#include "book_file_path.h"
#include "book_store.h"
#include "device_power.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#ifdef ESP_PLATFORM
#include "board_sd.h"
#include "book_progress.h"
#include "settings.h"
#include "usb_storage.h"
#else
#include <sys/statvfs.h>
#endif
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#ifndef READING_STATS_PARENT
#define READING_STATS_PARENT "/sdcard/.readpico"
#endif
#ifndef READING_STATS_ROOT
#define READING_STATS_ROOT READING_STATS_PARENT "/reading-stats"
#endif
#ifndef READING_JOURNAL_LEGACY_STORAGE
#define READING_JOURNAL_LEGACY_STORAGE "/flash/reading-journal"
#endif
#ifndef READING_STATS_BOOKS_DIR
#define READING_STATS_BOOKS_DIR "/sdcard/books"
#endif

static reading_journal_model_t s_model;
static reading_stats_month_t s_viewed_month, s_tail_month;
static reading_stats_book_detail_t s_book_detail;
static reading_journal_date_t s_today;
static bool s_started, s_loaded, s_card_ready, s_dirty_index, s_dirty_active;
static bool s_storage_error, s_capacity_error, s_history_read_error;
static int64_t s_retry_us, s_saved_us;

/* ---- 时钟与介质检查 / Clock and media probes ---- */

static int64_t wall_ms(void) {
    struct timeval value;
    gettimeofday(&value, NULL);
    int64_t now = (int64_t)value.tv_sec * 1000 + value.tv_usec / 1000;
    if (now < INT64_C(1704067200000)) {
        const pmu_snapshot_t *pmu = device_power_get();
        if (pmu && pmu->time_synced) now = (int64_t)pmu->unix_sec * 1000;
    }
    return now;
}

static bool tf_card_mounted(void) {
#ifdef ESP_PLATFORM
    if (usb_storage_active()) return false;
    // 巡检或统计期间保留未落盘记录。/ Keep pending journal records during health and space checks.
    return board_sd_is_mounted();
#else
    return true;
#endif
}

static bool ensure_stats_dir(void) {
    if (mkdir(READING_STATS_PARENT, 0755) != 0 && errno != EEXIST) return false;
    if (mkdir(READING_STATS_ROOT, 0755) != 0 && errno != EEXIST) return false;
    return true;
}

static void index_paths(char *main_p, size_t cap, char *tmp_p, char *bak_p) {
    snprintf(main_p, cap, "%s/index.bin", READING_STATS_ROOT);
    if (tmp_p) snprintf(tmp_p, cap, "%s/index.tmp", READING_STATS_ROOT);
    if (bak_p) snprintf(bak_p, cap, "%s/index.bak", READING_STATS_ROOT);
}

static void month_paths(uint32_t ym, char *main_p, size_t cap, char *tmp_p, char *bak_p) {
    snprintf(main_p, cap, "%s/m%06lu.bin", READING_STATS_ROOT, (unsigned long)ym);
    if (tmp_p) snprintf(tmp_p, cap, "%s/m%06lu.tmp", READING_STATS_ROOT, (unsigned long)ym);
    if (bak_p) snprintf(bak_p, cap, "%s/m%06lu.bak", READING_STATS_ROOT, (unsigned long)ym);
}

/* ---- 索引与分片的可重放提交 / Replayable commits for index and shards ---- */

#define STATS_TXN_MARKER READING_STATS_ROOT "/commit.bin"
#define STATS_TXN_TEMP READING_STATS_ROOT "/commit.tmp"
#define STATS_TXN_MAX (READING_STATS_MAX_MONTHS + 1u)
#define STATS_TXN_HEADER 12u
#define STATS_TXN_ENTRY 12u
#define STATS_TXN_LIMIT (STATS_TXN_HEADER + STATS_TXN_MAX * STATS_TXN_ENTRY)
#define STATS_TXN_FAT_CLUSTER_MAX (64u * 1024u)

// 写入事务独占。0 表示索引，其余条目是待替换月份。/ Single-writer transaction state. Zero denotes the index, other entries identify shards.
static uint8_t s_txn[STATS_TXN_LIMIT];
static unsigned s_txn_count;
static bool s_replay_pending, s_publish_pending;

// 限制单次卡读写长度，翻页时只在已返回的文件操作之间让路。同步与校验仍按整份文件执行。
// Bound each card transfer and yield between completed calls. Keep synchronization and verification at file granularity.
enum { JOURNAL_IO_CHUNK = 8192 };

static uint8_t *read_file_bytes(const char *path, size_t max_len, size_t *out_len, bool *missing) {
    reader_writer_yield(READER_WRITE_CARD);
    if (missing) *missing = false;
    if (out_len) *out_len = 0;
    FILE *file = fopen(path, "rb");
    if (!file) {
        if (missing && errno == ENOENT) *missing = true;
        return NULL;
    }
    bool ok = fseek(file, 0, SEEK_END) == 0;
    long length = ok ? ftell(file) : -1;
    uint8_t *bytes = length > 0 && (size_t)length <= max_len
        ? heap_caps_malloc((size_t)length, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : NULL;
    ok = bytes && fseek(file, 0, SEEK_SET) == 0;
    for (size_t pos = 0; ok && pos < (size_t)length; pos += JOURNAL_IO_CHUNK) {
        size_t n = (size_t)length - pos;
        if (n > JOURNAL_IO_CHUNK) n = JOURNAL_IO_CHUNK;
        reader_writer_yield(READER_WRITE_CARD);
        ok = fread(bytes + pos, 1, n, file) == n;
    }
    if (fclose(file)) ok = false;
    if (!ok) {
        free(bytes);
        return NULL;
    }
    if (out_len) *out_len = (size_t)length;
    return bytes;
}

static bool write_synced_file(const char *path, const uint8_t *bytes, size_t length) {
    reader_writer_yield(READER_WRITE_CARD);
    FILE *file = fopen(path, "wb");
    if (!file) return false;
    bool ok = true;
    for (size_t pos = 0; ok && pos < length; pos += JOURNAL_IO_CHUNK) {
        size_t n = length - pos;
        if (n > JOURNAL_IO_CHUNK) n = JOURNAL_IO_CHUNK;
        reader_writer_yield(READER_WRITE_CARD);
        ok = fwrite(bytes + pos, 1, n, file) == n;
    }
    reader_writer_yield(READER_WRITE_CARD);
    ok = ok && fflush(file) == 0 && fsync(fileno(file)) == 0;
    if (fclose(file) != 0) ok = false;
    if (!ok) (void)remove(path);
    return ok;
}

static uint32_t txn_read32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void txn_write32(uint8_t *p, uint32_t n) {
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(n >> (8u * i));
}

static uint32_t txn_hash(const uint8_t *p, size_t size) {
    uint32_t hash = UINT32_C(2166136261);
    while (size--) hash = (hash ^ *p++) * UINT32_C(16777619);
    return hash;
}

static void txn_paths(uint32_t ym, char main_p[192], char new_p[192], char bak_p[192]) {
    if (ym) {
        month_paths(ym, main_p, 192, NULL, bak_p);
        snprintf(new_p, 192, "%s/m%06lu.new", READING_STATS_ROOT, (unsigned long)ym);
    } else {
        index_paths(main_p, 192, NULL, bak_p);
        snprintf(new_p, 192, "%s/index.new", READING_STATS_ROOT);
    }
}

static bool remove_if_present(const char *path) {
    return remove(path) == 0 || errno == ENOENT;
}

static bool txn_matches(const char *path, uint32_t size, uint32_t hash) {
    size_t actual = 0;
    uint8_t *bytes = read_file_bytes(path, size, &actual, NULL);
    bool ok = bytes && actual == size && txn_hash(bytes, actual) == hash;
    free(bytes);
    return ok;
}

static bool txn_install(const uint8_t *entry) {
    uint32_t ym = txn_read32(entry), size = txn_read32(entry + 4), hash = txn_read32(entry + 8);
    char main_p[192], new_p[192], bak_p[192];
    txn_paths(ym, main_p, new_p, bak_p);
    if (txn_matches(main_p, size, hash)) return true;
    size_t actual = 0;
    uint8_t *bytes = read_file_bytes(new_p, size, &actual, NULL);
    // FAT 改名在断电时可能留下两个指向同一簇链的名字。复制到独立文件，保留来源直到全量校验结束。
    // A torn FAT rename can alias two names to one cluster chain. Copy into an independent file and retain the source through verification.
    bool ok = bytes && actual == size && txn_hash(bytes, actual) == hash && write_synced_file(main_p, bytes, actual);
    free(bytes);
    return ok && txn_matches(main_p, size, hash);
}

static bool sync_commit_flag(void) {
    reader_writer_yield(READER_WRITE_CARD);
    FILE *file = fopen(STATS_TXN_MARKER, "wb");
    if (!file) return false;
    bool ok = fflush(file) == 0 && fsync(fileno(file)) == 0;
    return fclose(file) == 0 && ok;
}

static bool recover_transaction(void) {
    if (s_publish_pending) {
        if (!sync_commit_flag()) return false;
        s_publish_pending = false;
    }
    struct stat flag;
    if (stat(STATS_TXN_MARKER, &flag) != 0) return errno == ENOENT;
    if (!S_ISREG(flag.st_mode) || flag.st_size != 0) return false;
    size_t length = 0;
    uint8_t *bytes = read_file_bytes(STATS_TXN_TEMP, STATS_TXN_LIMIT, &length, NULL);
    if (!bytes) return false;
    unsigned count = length >= STATS_TXN_HEADER ? txn_read32(bytes + 4) : 0;
    bool ok = count && count <= STATS_TXN_MAX && length == STATS_TXN_HEADER + count * STATS_TXN_ENTRY &&
              !memcmp(bytes, "MGT2", 4) && txn_read32(bytes + 8) == txn_hash(bytes + STATS_TXN_HEADER, length - STATS_TXN_HEADER);
    for (unsigned i = 0; ok && i < count; ++i) {
        const uint8_t *e = bytes + STATS_TXN_HEADER + i * STATS_TXN_ENTRY;
        uint32_t ym = txn_read32(e), size = txn_read32(e + 4);
        reading_journal_date_t date;
        ok = (i + 1 == count ? ym == 0 : reading_stats_month_info(ym, &date)) &&
             size > 0 && size <= (ym ? READING_JOURNAL_FILE_LIMIT : READING_STATS_INDEX_LIMIT);
        for (unsigned k = 0; ok && k < i; ++k)
            if (txn_read32(bytes + STATS_TXN_HEADER + k * STATS_TXN_ENTRY) == ym) ok = false;
    }
    for (unsigned i = 0; ok && i < count; ++i)
        ok = txn_install(bytes + STATS_TXN_HEADER + i * STATS_TXN_ENTRY);
    ok = ok && remove_if_present(STATS_TXN_MARKER);
    if (ok) {
        for (unsigned i = 0; i < count; ++i) {
            char main_p[192], new_p[192], bak_p[192];
            txn_paths(txn_read32(bytes + STATS_TXN_HEADER + i * STATS_TXN_ENTRY), main_p, new_p, bak_p);
            (void)remove(new_p);
            (void)remove(bak_p);
        }
        (void)remove(STATS_TXN_TEMP);
    }
    free(bytes);
    return ok;
}

static bool txn_begin(bool *pending) {
    s_txn_count = 0;
    *pending = !recover_transaction();
    return !*pending && ensure_stats_dir();
}

static void txn_discard_uncommitted(void) {
    for (unsigned i = 0; i < s_txn_count; ++i) {
        char main_p[192], new_p[192], bak_p[192];
        txn_paths(txn_read32(s_txn + STATS_TXN_HEADER + i * STATS_TXN_ENTRY), main_p, new_p, bak_p);
        (void)remove(new_p);
    }
    s_txn_count = 0;
}

static bool txn_stage(uint32_t ym, const uint8_t *bytes, size_t length) {
    if (s_txn_count >= STATS_TXN_MAX) return false;
    char main_p[192], new_p[192], bak_p[192];
    txn_paths(ym, main_p, new_p, bak_p);
    if (!write_synced_file(new_p, bytes, length)) return false;
    uint8_t *e = s_txn + STATS_TXN_HEADER + s_txn_count++ * STATS_TXN_ENTRY;
    txn_write32(e, ym);
    txn_write32(e + 4, (uint32_t)length);
    txn_write32(e + 8, txn_hash(bytes, length));
    return true;
}

static bool txn_stage_month(const reading_stats_month_t *m) {
    size_t length = reading_stats_month_encode(m, NULL, 0);
    if (!m->month || !length || length > READING_JOURNAL_FILE_LIMIT) return false;
    uint8_t *bytes = heap_caps_malloc(length, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!bytes) return false;
    bool ok = reading_stats_month_encode(m, bytes, length) == length && txn_stage(m->month, bytes, length);
    free(bytes);
    return ok;
}

static bool txn_stage_index(const reading_journal_model_t *model) {
    size_t length = reading_stats_index_encode(model, NULL, 0);
    if (!length || length > READING_STATS_INDEX_LIMIT) return false;
    uint8_t *bytes = heap_caps_malloc(length, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!bytes) return false;
    bool ok = reading_stats_index_encode(model, bytes, length) == length && txn_stage(0, bytes, length);
    free(bytes);
    return ok;
}

static bool txn_has_install_space(void) {
    // 不把旧正式文件能释放的空间算在内。按 512 字节扇区的最大 FAT 簇，给每个新目录项及标记预留扩容余量。
    // Do not count space freed by old targets. Budget a maximum 512-byte-sector FAT cluster for each directory entry and the flag.
    uint64_t required = (uint64_t)(s_txn_count + 1) * STATS_TXN_FAT_CLUSTER_MAX;
    for (unsigned i = 0; i < s_txn_count; ++i) {
        uint32_t size = txn_read32(s_txn + STATS_TXN_HEADER + i * STATS_TXN_ENTRY + 4);
        required += ((size + STATS_TXN_FAT_CLUSTER_MAX - 1) / STATS_TXN_FAT_CLUSTER_MAX) * STATS_TXN_FAT_CLUSTER_MAX;
    }
#ifdef ESP_PLATFORM
    reader_writer_yield(READER_WRITE_CARD);
    return board_sd_has_space_pausable(required, reader_writer_card_pause_requested);
#else
    struct statvfs info;
    return statvfs(READING_STATS_ROOT, &info) == 0 && (uint64_t)info.f_bavail * info.f_frsize >= required;
#endif
}

// 同步空标记是提交点；此前已单独同步清单和数据。之后不回退 RAM，下次轮询或启动补完安装。
// Syncing the empty flag commits the separately synced manifest and data. Afterward retain RAM and finish on poll or boot.
static bool txn_commit(const reading_journal_model_t *model, bool staged, bool *pending) {
    bool ok = staged && txn_stage_index(model);
    if (ok) {
        size_t entries = s_txn_count * STATS_TXN_ENTRY;
        memcpy(s_txn, "MGT2", 4);
        txn_write32(s_txn + 4, s_txn_count);
        txn_write32(s_txn + 8, txn_hash(s_txn + STATS_TXN_HEADER, entries));
        ok = write_synced_file(STATS_TXN_TEMP, s_txn, STATS_TXN_HEADER + entries) && txn_has_install_space();
        if (ok && !sync_commit_flag()) {
            struct stat flag;
            // 能确认标记不存在才撤销；状态不明时保留准备副本，下次先补同步标记。
            // Abort only if the flag is definitely absent. Otherwise keep the prepared copy and retry syncing the flag.
            ok = stat(STATS_TXN_MARKER, &flag) == 0 || errno != ENOENT;
            s_publish_pending = ok;
        }
    }
    if (!ok) {
        txn_discard_uncommitted();
        (void)remove(STATS_TXN_TEMP);
        return false;
    }
    s_txn_count = 0;
    *pending = !recover_transaction();
    return true;
}

static int load_month_shard(uint32_t ym, reading_stats_month_t *out) {
    if (!ym || !out) return -1;
    char main_p[192], bak_p[192];
    month_paths(ym, main_p, sizeof(main_p), NULL, bak_p);
    bool missing = false;
    size_t len = 0;
    uint8_t *bytes = read_file_bytes(main_p, READING_JOURNAL_FILE_LIMIT, &len, &missing);
    // 只兼容旧版单文件替换尚未发布的 .bak；已存在但损坏的主文件不得静默退回另一个代次。
    // Read old pre-publication .bak files only when the primary is missing, never as a stale fallback for corruption.
    if (missing) bytes = read_file_bytes(bak_p, READING_JOURNAL_FILE_LIMIT, &len, &missing);
    if (!bytes) return missing ? 0 : -1;
    reading_stats_month_t decoded = {0};
    bool ok = reading_stats_month_decode(&decoded, bytes, len) && decoded.month == ym;
    free(bytes);
    if (!ok) {
        reading_stats_month_clear(&decoded);
        return -1;
    }
    reading_stats_month_clear(out);
    *out = decoded;
    return 1;
}

static int load_index(reading_journal_model_t *out) {
    char main_p[192], bak_p[192];
    index_paths(main_p, sizeof(main_p), NULL, bak_p);
    bool missing = false;
    size_t len = 0;
    uint8_t *bytes = read_file_bytes(main_p, READING_STATS_INDEX_LIMIT, &len, &missing);
    if (missing) bytes = read_file_bytes(bak_p, READING_STATS_INDEX_LIMIT, &len, &missing);
    if (!bytes) return missing ? 0 : -1;
    bool ok = reading_stats_index_decode(out, bytes, len);
    free(bytes);
    return ok ? 1 : -1;
}

// 与索引目录核对，区分“从未有记录”和“预期文件读不到”。/ Distinguish an empty month from a missing expected shard.
static bool load_known_month(const reading_journal_model_t *model, uint32_t ym, reading_stats_month_t *out) {
    int status = load_month_shard(ym, out);
    if (status != (reading_stats_has_month(model, ym) ? 1 : 0)) {
        reading_stats_month_clear(out);
        out->month = 0;
        return false;
    }
    if (status == 0) out->month = ym;
    return true;
}

static bool clone_index(reading_journal_model_t *out, const reading_journal_model_t *model) {
    size_t size = reading_stats_index_encode(model, NULL, 0);
    if (!size) return false;
    uint8_t *bytes = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!bytes) return false;
    bool ok = reading_stats_index_encode(model, bytes, size) == size && reading_stats_index_decode(out, bytes, size);
    free(bytes);
    return ok;
}

/* ---- 旧机内 KJR1/KJR2 无损迁移 / Lossless migration from legacy internal KJR1/KJR2 ---- */

static int read_legacy_slot(int slot, reading_stats_month_t *m_out, reading_streak_t *s_out, uint64_t *seq) {
    char path[160];
    snprintf(path, sizeof(path), "%s-%d.bin", READING_JOURNAL_LEGACY_STORAGE, slot);
    bool missing = false;
    size_t len = 0;
    uint8_t *bytes = read_file_bytes(path, READING_JOURNAL_FILE_LIMIT, &len, &missing);
    if (!bytes) return missing ? 0 : -1;
    bool ok = reading_journal_decode_legacy(m_out, s_out, seq, bytes, len);
    free(bytes);
    return ok ? 1 : -1;
}

static bool try_migrate_legacy(reading_journal_model_t *dst, const reading_journal_date_t *date, bool *pending) {
    if (book_store_prepare_or_init_blank() != ESP_OK) return false;
    reading_stats_month_t months[2] = {{0}, {0}}, target = {0};
    reading_streak_t streaks[2] = {{0}, {0}};
    uint64_t seqs[2] = {0, 0};
    int st[2] = {
        read_legacy_slot(0, &months[0], &streaks[0], &seqs[0]),
        read_legacy_slot(1, &months[1], &streaks[1], &seqs[1]),
    };
    int chosen = (st[1] == 1 && (st[0] != 1 || seqs[1] > seqs[0])) ? 1 : 0;
    bool ok = st[0] == 0 && st[1] == 0;
    if (st[chosen] == 1) {
        bool has_rows = months[chosen].records != NULL;
        ok = (!has_rows || load_known_month(dst, months[chosen].month, &target)) &&
             reading_stats_import_legacy(dst, &target, &months[chosen], &streaks[chosen], date) &&
             txn_begin(pending) && txn_commit(dst, !has_rows || txn_stage_month(&target), pending) && !*pending;
    }
    reading_stats_month_clear(&target);
    reading_stats_month_clear(&months[0]);
    reading_stats_month_clear(&months[1]);
    return ok;
}

// 初次开书可同步加载。读卡失败后的定时重试只填写独立候选，由 UI 在收回后接管。
// Initial open may load synchronously. Timed retries build a separate candidate for adoption on the UI.
static struct {
    reading_journal_model_t model;
    reading_journal_date_t date;
    bool ok, dirty, replay;
} s_load;

static void read_journal(void) {
    s_load.replay = !recover_transaction();
    if (s_load.replay) return;
    reading_journal_model_t *model = &s_load.model;
    const reading_journal_date_t *date = &s_load.date;
    int status = load_index(model);
    if (status < 0 || (status == 0 && !try_migrate_legacy(model, date, &s_load.replay))) return;
    uint32_t ym = date->serial ? (uint32_t)(date->year * 100 + date->month) : 0;
    if (ym && !load_known_month(model, ym, &model->active)) return;
    s_load.dirty = reading_journal_sync(model, date);
    s_load.ok = true;
}

/* ---- 旧书路径的精确识别 / Exact identification of legacy book paths ---- */

static bool regular_file_size(const char *path, uint32_t *size) {
    struct stat st;
    if (!path || !*path || stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        (uint64_t)st.st_size > UINT32_MAX) return false;
    *size = (uint32_t)st.st_size;
    return true;
}

typedef struct {
    const reading_stats_book_t *bk;
    char best_path[READING_STATS_PATH_MAX];
    uint32_t best_size;
} book_resolve_ctx_t;

static bool join_path(char *out, size_t cap, const char *dir, const char *name) {
    if (!out || !cap || !dir || !*dir || !name || !*name) return false;
    size_t dlen = strlen(dir);
    size_t nlen = strlen(name);
    if (dlen + 1u + nlen >= cap) return false;
    memcpy(out, dir, dlen);
    out[dlen] = '/';
    memcpy(out + dlen + 1u, name, nlen + 1u);
    return true;
}

static void consider_book_candidate(book_resolve_ctx_t *ctx, const char *cand_path, uint32_t cand_size) {
    if (ctx->best_path[0] || strlen(cand_path) >= READING_STATS_PATH_MAX ||
        reading_journal_book_id(cand_path, cand_size) != ctx->bk->book) return;
    snprintf(ctx->best_path, sizeof(ctx->best_path), "%s", cand_path);
    ctx->best_size = cand_size;
}

#ifdef ESP_PLATFORM
static bool resolve_progress_visit(const char *path, const book_progress_t *progress, void *arg) {
    (void)progress;
    book_resolve_ctx_t *ctx = (book_resolve_ctx_t *)arg;
    if (!path || !*path || !book_file_path_supported(path)) return true;
    struct stat st;
    if (stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size >= 0 && (uint64_t)st.st_size <= UINT32_MAX) {
        consider_book_candidate(ctx, path, (uint32_t)st.st_size);
    }
    return !ctx->best_path[0];
}
#endif

static void scan_dir_files(const char *dir_path, book_resolve_ctx_t *ctx) {
    DIR *dir = opendir(dir_path);
    if (!dir) return;
    struct dirent *ent;
    char child[READING_STATS_PATH_MAX];
    while (!ctx->best_path[0] && (ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        if (!join_path(child, sizeof(child), dir_path, ent->d_name) || !book_file_path_supported(child)) continue;
        struct stat st;
        if (stat(child, &st) == 0 && S_ISREG(st.st_mode) && st.st_size >= 0 && (uint64_t)st.st_size <= UINT32_MAX) {
            consider_book_candidate(ctx, child, (uint32_t)st.st_size);
        }
    }
    closedir(dir);
}

static void scan_book_root_for_match(const char *root_dir, book_resolve_ctx_t *ctx) {
    if (!root_dir || !*root_dir || ctx->best_path[0]) return;
    // 先扫描根目录书籍，再扫描一级分类子目录（与书架一级分类结构一致，非递归控制栈占用）。
    // Scan root files first, then 1st-level category subdirectories (matches shelf layout, non-recursive for lean stack).
    scan_dir_files(root_dir, ctx);
    if (ctx->best_path[0]) return;

    DIR *dir = opendir(root_dir);
    if (!dir) return;
    struct dirent *ent;
    char sub[READING_STATS_PATH_MAX];
    while (!ctx->best_path[0] && (ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        if (!join_path(sub, sizeof(sub), root_dir, ent->d_name)) continue;
        struct stat st;
        if (stat(sub, &st) == 0 && S_ISDIR(st.st_mode)) {
            scan_dir_files(sub, ctx);
        }
    }
    closedir(dir);
}

static bool resolve_book_file(const reading_stats_book_t *bk, char out_path[READING_STATS_PATH_MAX],
                              uint32_t *out_size) {
    if (!bk || !out_path || !out_size) return false;
    book_resolve_ctx_t ctx = {.bk = bk};
#ifdef ESP_PLATFORM
    (void)book_progress_list(resolve_progress_visit, &ctx);
    if (!ctx.best_path[0]) {
        const char *main_root = app_settings_books_dir();
        scan_book_root_for_match(main_root, &ctx);
        if (!ctx.best_path[0] && strcmp(main_root, "/sdcard/books") == 0) {
            scan_book_root_for_match("/sdcard/book", &ctx);
        }
        if (!ctx.best_path[0] && book_store_flash_ready()) {
            scan_book_root_for_match("/flash/books", &ctx);
        }
    }
#else
    scan_book_root_for_match(READING_STATS_BOOKS_DIR, &ctx);
#endif
    if (!ctx.best_path[0]) return false;
    snprintf(out_path, READING_STATS_PATH_MAX, "%s", ctx.best_path);
    *out_size = ctx.best_size;
    return true;
}

static bool relocate_book_id_internal(uint64_t old_id, uint64_t new_id, const char *new_path, uint32_t file_size) {
    if (!reading_stats_find_book(&s_model, old_id)) return true;
    if (!app_reading_journal_flush() || !txn_begin(&s_replay_pending)) return false;
    reading_journal_model_t candidate = {0};
    bool ok = clone_index(&candidate, &s_model);
    uint32_t active = s_model.active.month;
    if (ok && active) ok = load_known_month(&s_model, active, &candidate.active);
    if (ok && new_id != old_id) {
        for (unsigned i = 0; ok && i < s_model.month_count; ++i) {
            uint32_t ym = s_model.months[i];
            reading_stats_month_t archived = {0};
            reading_stats_month_t *month = ym == active ? &candidate.active : &archived;
            if (ym != active) ok = load_known_month(&s_model, ym, month);
            if (ok && reading_stats_relocate_month(month, old_id, new_id)) ok = txn_stage_month(month);
            reading_stats_month_clear(&archived);
        }
    }
    if (ok) ok = reading_stats_relocate_book(&candidate, old_id, new_id, new_path, file_size);
    if (txn_commit(&candidate, ok, &s_replay_pending)) {
        reading_journal_clear(&s_model);
        s_model = candidate;
        (void)reading_stats_relocate_month(&s_viewed_month, old_id, new_id);
    } else {
        ok = false;
        reading_journal_clear(&candidate);
    }
    s_storage_error = !ok || s_replay_pending;
    return !s_storage_error;
}

/* ---- 公共服务接口 / Public service API ---- */

// 事务缓冲及发布标记按写入者独占。主任务仅复制有效元素，编码、校验、同步与回读均在写入者完成。
// One writer owns the transaction buffer and publish flag. Copy only live elements on the UI, encode, verify and sync on the writer.
static struct {
    reading_journal_model_t model;
    reading_stats_month_t tail;
    uint32_t unchecked_month;
    bool active, committed, replay, replay_only;
} s_save;
static bool s_writing, s_due, s_tail_changed;
static uint32_t s_unchecked_month;

static bool save_model(const reading_journal_model_t *model, const reading_stats_month_t *tail,
                       bool active, uint32_t unchecked_month, bool *replay) {
    if (!txn_begin(replay)) return false;
    if (unchecked_month) {
        // 自然跨月时首次写入前核对索引之外没有孤立分片；损坏或读取失败均不得覆盖。
        // On natural rollover, refuse to overwrite an unexpected, damaged or unreadable shard outside the index.
        reading_stats_month_t existing = {0};
        int status = load_month_shard(unchecked_month, &existing);
        reading_stats_month_clear(&existing);
        if (status != 0) return false;
    }
    return txn_commit(model,
        (!tail->month || txn_stage_month(tail)) && (!active || txn_stage_month(&model->active)), replay);
}

static void retire_tail(void) {
    if (s_viewed_month.month && s_viewed_month.month == s_tail_month.month) {
        reading_stats_month_clear(&s_viewed_month);
        s_viewed_month = s_tail_month;
        memset(&s_tail_month, 0, sizeof(s_tail_month));
    } else {
        reading_stats_month_clear(&s_tail_month);
        s_tail_month.month = 0;
    }
}

static void *copy_rows(const void *src, size_t count, size_t size) {
    if (!count) return NULL;
    void *rows = heap_caps_malloc(count * size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (rows && src) memcpy(rows, src, count * size);
    return rows;
}

static bool copy_month(reading_stats_month_t *dst, const reading_stats_month_t *src) {
    *dst = *src;
    dst->records = copy_rows(NULL, src->count, sizeof(*src->records));
    if (src->count && !dst->records) return false;
    const reading_journal_record_t *row = src->records;
    for (unsigned i = 0; i < src->count; ++i, row = row->next) {
        if (!row) return false;
        dst->records[i] = *row;
        dst->records[i].next = i + 1 < src->count ? &dst->records[i + 1] : NULL;
    }
    return !row;
}

static bool snapshot_model(void) {
#ifdef ESP_PLATFORM
    // 留出一份编码缓冲和同章预绘余量，避免快照触发清理或挤掉新页。
    // Reserve a codec buffer and page prefetch headroom before copying the index and active rows.
    const size_t rows = (s_dirty_active ? s_model.active.count : 0) + s_tail_month.count;
    const size_t need = s_model.book_count * sizeof(*s_model.books) + s_model.day_count * sizeof(*s_model.days) +
        s_model.month_count * sizeof(*s_model.months) + rows * sizeof(reading_journal_record_t) +
        READING_JOURNAL_FILE_LIMIT + 1024u * 1024u;
    if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) < need) return false;
#endif
    reading_journal_model_t *m = &s_save.model;
    m->streak = s_model.streak;
    m->book_count = s_model.book_count;
    m->day_count = s_model.day_count;
    m->month_count = s_model.month_count;
    m->books = copy_rows(s_model.books, m->book_count, sizeof(*m->books));
    m->days = copy_rows(s_model.days, m->day_count, sizeof(*m->days));
    m->months = copy_rows(s_model.months, m->month_count, sizeof(*m->months));
    s_save.active = s_dirty_active;
    s_save.unchecked_month = s_unchecked_month;
    return (!m->book_count || m->books) && (!m->day_count || m->days) && (!m->month_count || m->months) &&
           (!s_save.active || copy_month(&m->active, &s_model.active)) && copy_month(&s_save.tail, &s_tail_month);
}

static void release_snapshot(void) {
    // 月记录为整块分配，不能逐节点释放。/ Each month is a single allocation, not individually owned nodes.
    free(s_save.model.books);
    free(s_save.model.days);
    free(s_save.model.months);
    free(s_save.model.active.records);
    free(s_save.tail.records);
    memset(&s_save, 0, sizeof(s_save));
}

static void write_journal(void) {
    if (s_save.replay_only) {
        // 已提交的副本只需安装，不再写一遍相同的索引。/ A committed snapshot needs installation only, without re-staging its index.
        s_save.replay = !recover_transaction();
        s_save.committed = true;
        return;
    }
    s_save.committed = save_model(&s_save.model, &s_save.tail, s_save.active, s_save.unchecked_month, &s_save.replay);
}

static void finish_journal(void) {
    s_writing = false;
    s_replay_pending = s_save.replay;
    s_storage_error = !s_save.committed || s_replay_pending;
    s_saved_us = esp_timer_get_time();
    if (s_replay_pending) s_retry_us = s_saved_us + INT64_C(30000000);
    if (!s_save.committed) {
        s_dirty_index = true;
        s_dirty_active |= s_save.active && s_save.model.active.month == s_model.active.month;
    } else {
        if (s_save.unchecked_month == s_unchecked_month) s_unchecked_month = 0;
        if (s_save.tail.month && !s_tail_changed) retire_tail();
    }
    release_snapshot();
}

static void finish_load(void) {
    s_writing = false;
    s_replay_pending = s_load.replay;
    s_storage_error = !s_load.ok;
    s_loaded = s_load.ok;
    if (s_loaded) {
        reading_journal_clear(&s_model);
        s_model = s_load.model;
        s_dirty_index = s_load.dirty;
    } else {
        reading_journal_clear(&s_load.model);
        s_retry_us = esp_timer_get_time() + INT64_C(30000000);
    }
    memset(&s_load, 0, sizeof(s_load));
}

static void join_journal(void) {
    if (s_writing) (void)reader_writer_collect(READER_WRITE_CARD, true);
}

bool app_reading_journal_flush(void) {
    join_journal();
    if (!s_started) return true;
    if (!tf_card_mounted()) return false;
    if (s_replay_pending) {
        s_storage_error = s_replay_pending = !recover_transaction();
        if (s_replay_pending) return false;
    }
    if (!s_dirty_index && !s_dirty_active && !s_tail_month.month) return true;
    if (!s_loaded) return false;
    bool ok = save_model(&s_model, &s_tail_month, s_dirty_active, s_unchecked_month, &s_replay_pending);
    if (ok) {
        s_unchecked_month = 0;
        retire_tail();
        s_dirty_index = s_dirty_active = false;
    }
    s_due = false;
    s_storage_error = !ok || s_replay_pending;
    s_saved_us = esp_timer_get_time();
    return !s_storage_error;
}

void app_reading_journal_on_media_lost(void) {
    join_journal();
    s_due = false;
    s_unchecked_month = 0;
    s_card_ready = s_loaded = s_storage_error = s_capacity_error = s_history_read_error = false;
    s_replay_pending = s_publish_pending = false;
    reading_stats_month_clear(&s_viewed_month);
    reading_stats_month_clear(&s_tail_month);
    s_viewed_month.month = s_tail_month.month = 0;
    reading_stats_book_detail_clear(&s_book_detail);
    reading_journal_clear(&s_model);
    s_dirty_index = s_dirty_active = false;
}

void app_reading_journal_on_media_ready(void) {
    s_retry_us = 0;
    s_card_ready = tf_card_mounted();
}

static bool poll_at(int64_t wall, bool retry_now, bool reading) {
    s_started = true;
    reading_journal_date_t today = {0};
    (void)reading_journal_date(wall, &today);
    const int32_t yesterday = s_today.serial;
    bool changed = today.serial != s_today.serial;
    s_today = today;
    bool mounted = tf_card_mounted();
    if (!mounted) {
        if (s_card_ready) {
            app_reading_journal_on_media_lost();
            return true;
        }
        return changed;
    }
    if (!s_card_ready) {
        s_card_ready = true;
        s_retry_us = 0;
        changed = true;
    }
    bool old_error = s_storage_error;
    int64_t now = esp_timer_get_time();
    uint32_t ym = today.serial ? (uint32_t)(today.year * 100 + today.month) : 0;
    // 翻页计时只更新活动模型，旧月链表留给空闲回收。/ Leave completed snapshots and old month lists for idle reaping during reading.
    if (!reading && s_writing) (void)reader_writer_collect(READER_WRITE_CARD, false);
    bool retry = retry_now || now >= s_retry_us;
    bool needs_month = s_loaded && ym && s_model.active.month != ym;
    if (reading && !s_loaded && (s_writing || s_storage_error)) return changed;
    if (reading && needs_month && today.day == 1 && today.serial == yesterday + 1 &&
        reading_stats_month_step(s_model.active.month, 1) == ym &&
        !s_tail_month.month && !s_unchecked_month && !reading_stats_has_month(&s_model, ym)) {
        // 旧月整表换手给尾月，保留尚未提交的末笔和跨午夜拆分；不等待前一次统计写卡。
        // Move the prior shard into the tail for unsaved edits and split-midnight events, without joining a card writer.
        if (s_model.active.count) s_tail_month = s_model.active;
        s_model.active = (reading_stats_month_t){.month = ym};
        s_unchecked_month = ym;
        s_dirty_index = s_due = s_tail_changed = true;
        s_dirty_active = false;
        needs_month = false;
    }
    if (s_writing && needs_month) join_journal();
    if (!s_writing && s_replay_pending && retry && (!reading || !s_loaded || needs_month)) {
        s_retry_us = now + INT64_C(30000000);
        s_replay_pending = !recover_transaction();
        s_storage_error = s_replay_pending;
    }
    if (!s_writing && !s_replay_pending && (!s_loaded || needs_month) && (retry || changed)) {
        s_retry_us = now + INT64_C(30000000);
        if (!s_loaded) {
            s_load.date = today;
            read_journal();
            finish_load();
            changed |= s_loaded;
        } else {
            reading_stats_month_t loaded = {0};
            // 只有新月数据可读、旧月脏数据已提交，才放弃旧月缓存。
            // Switch only after the incoming shard can be read and the outgoing data is committed.
            if (app_reading_journal_flush() && load_known_month(&s_model, ym, &loaded)) {
                reading_stats_month_clear(&s_model.active);
                s_model.active = loaded;
                if (s_viewed_month.month == ym) {
                    reading_stats_month_clear(&s_viewed_month);
                    s_viewed_month.month = 0;
                }
                s_storage_error = s_capacity_error = false;
                changed = true;
            } else {
                reading_stats_month_clear(&loaded);
                s_storage_error = true;
            }
        }
    }
    if (s_loaded && ym && s_model.active.month == ym) {
        if (reading_journal_sync(&s_model, &s_today)) {
            s_dirty_index = true;
            changed = true;
        }
        if (s_dirty_index || s_dirty_active) {
            s_due |= changed || (!s_writing && now - s_saved_us >= INT64_C(60000000));
            if (!reading && s_due && !s_writing && !s_replay_pending) (void)app_reading_journal_flush();
        }
    }
    return changed || old_error != s_storage_error;
}

bool app_reading_journal_poll(void) {
    return poll_at(wall_ms(), false, false);
}

void app_reading_journal_reader_poll(void) {
    (void)poll_at(wall_ms(), false, true);
}

void app_reading_journal_idle(void) {
    if (!reader_writer_collect(READER_WRITE_CARD, false) || !s_card_ready) return;
    int64_t now = esp_timer_get_time();
    if (!s_loaded) {
        if (s_storage_error && now >= s_retry_us && tf_card_mounted()) {
            s_load.date = s_today;
            s_writing = reader_writer_start(READER_WRITE_CARD, read_journal, finish_load);
            s_retry_us = now + INT64_C(30000000);
        }
        return;
    }
    if (s_replay_pending ? now < s_retry_us : !s_due) return;
    if (!tf_card_mounted()) return;
    s_save.replay_only = s_replay_pending && !s_dirty_index && !s_dirty_active && !s_tail_month.month;
    if ((!s_save.replay_only && !snapshot_model()) ||
        !reader_writer_start(READER_WRITE_CARD, write_journal, finish_journal)) {
        release_snapshot();
        s_saved_us = now;
        if (s_replay_pending) s_retry_us = now + INT64_C(30000000);
        s_due = false;
        return;
    }
    // 投递后只累积新脏位，失败再合并旧脏位。/ Re-arm only new edits after submission, merging old dirty flags on failure.
    s_writing = true;
    s_dirty_active = s_dirty_index = s_due = s_tail_changed = false;
}

void app_reading_journal_record(const char *path, const char *title, uint32_t file_size,
                                unsigned chapter, uint32_t milliseconds, uint32_t turns, int pct) {
    if (!path || !*path || !title || !*title) return;
    int64_t now = wall_ms();
    (void)poll_at(now, false, true);
    if (!s_today.serial || !s_loaded ||
        s_model.active.month != (uint32_t)(s_today.year * 100 + s_today.month)) return;
    if (milliseconds > 5000u) milliseconds = 0;

    // 每笔至多五秒，只有跨分钟才可能换日；开罗等地进入夏令时会跳过零点。
    // Events span at most five seconds. Compare dates across minute boundaries, including skipped midnights.
    uint32_t current = milliseconds;
    uint32_t elapsed = (uint32_t)(now % 60000);
    if (elapsed < milliseconds && device_local_seconds((now - milliseconds) / 1000) / 86400 != s_today.serial)
        current = elapsed;
    if (current < milliseconds) {
        reading_journal_date_t yesterday;
        if (reading_stats_date_from_serial(s_today.serial - 1, &yesterday)) {
            uint32_t ym = (uint32_t)(yesterday.year * 100 + yesterday.month);
            reading_stats_month_t *month = &s_model.active;
            if (ym != month->month) {
                month = &s_tail_month;
                if (!month->month && !load_known_month(&s_model, ym, month)) {
                    s_storage_error = true;
                    return;
                }
                if (month->month != ym) return;
            }
            if (!reading_stats_record_in_month(&s_model, month, &yesterday, path, title, file_size,
                                               chapter, milliseconds - current, 0, pct)) {
                if (month == &s_tail_month && !month->records) month->month = 0;
                s_capacity_error = true;
            } else {
                s_dirty_index = true;
                if (month == &s_model.active) s_dirty_active = true;
                else s_tail_changed = true;
            }
        }
    }
    if (reading_stats_record(&s_model, &s_today, path, title, file_size, chapter, current, turns, pct)) {
        s_dirty_index = s_dirty_active = true;
    } else {
        s_capacity_error = true;
    }
}

bool app_reading_journal_relocate(const char *old_path, const char *new_path, uint32_t file_size) {
    (void)app_reading_journal_poll();
    if (!s_card_ready) return true;
    if (!s_loaded) return false;
    uint64_t old_id = reading_journal_book_id(old_path, file_size);
    uint64_t new_id = reading_journal_book_id(new_path, file_size);
    if (old_id == new_id) return app_reading_journal_flush();

    bool ok = relocate_book_id_internal(old_id, new_id, new_path, file_size);
    if (ok && s_book_detail.valid && s_book_detail.book.book == old_id) {
        (void)app_reading_journal_load_book_detail(new_id);
    }
    return ok;
}

bool app_reading_journal_has_book(uint64_t book_id) {
    if (!book_id) return false;
    if (reading_stats_find_book(&s_model, book_id)) return true;
    for (const reading_journal_record_t *r = s_model.active.records; r; r = r->next) {
        if (r->book == book_id) return true;
    }
    return false;
}

void app_reading_journal_select_month(uint32_t ym) {
    join_journal();
    if (!ym || ym == s_model.active.month || ym == s_tail_month.month || s_viewed_month.month == ym) return;
    if (!s_card_ready || !s_loaded || s_replay_pending) return;
    s_history_read_error = !load_known_month(&s_model, ym, &s_viewed_month);
}

bool app_reading_journal_load_book_detail(uint64_t book_id) {
    join_journal();
    reading_stats_book_detail_clear(&s_book_detail);
    s_history_read_error = false;
    if (!book_id || !s_card_ready || !s_loaded || s_replay_pending) return false;
    const reading_stats_book_t *bk = reading_stats_find_book(&s_model, book_id);
    if (!bk) return false;

    uint32_t size = 0;
    bool exists = regular_file_size(bk->path, &size) && reading_journal_book_id(bk->path, size) == book_id;
    if (!exists && !bk->path[0]) {
        // 旧记录仅保存 ID，可补回经完整身份验证的路径，不猜测改名或同名书。
        // Legacy records contain only an ID; recover exact paths without guessing renames or matching titles.
        char found_path[READING_STATS_PATH_MAX];
        if (resolve_book_file(bk, found_path, &size)) {
            if (!relocate_book_id_internal(book_id, book_id, found_path, size)) return false;
            bk = reading_stats_find_book(&s_model, book_id);
            exists = bk != NULL;
            if (!bk) return false;
        }
    }

    s_book_detail.book = *bk;
    s_book_detail.valid = true;
    s_book_detail.file_exists = exists;

    uint32_t first_ym = 0, last_ym = 999999u;
    reading_journal_date_t d;
    if (bk->first_day && reading_stats_date_from_serial(bk->first_day, &d))
        first_ym = (uint32_t)(d.year * 100 + d.month);
    if (bk->last_day && reading_stats_date_from_serial(bk->last_day, &d))
        last_ym = (uint32_t)(d.year * 100 + d.month);

    for (unsigned i = 0; i < s_model.month_count; ++i) {
        uint32_t ym = s_model.months[i];
        if (ym < first_ym || ym > last_ym) continue;
        reading_stats_month_t archived = {0};
        const reading_stats_month_t *month = ym == s_model.active.month ? &s_model.active :
            ym == s_tail_month.month ? &s_tail_month : &archived;
        bool ok = (month != &archived || load_known_month(&s_model, ym, &archived)) &&
                  reading_stats_book_detail_append_month(&s_book_detail, month, book_id);
        reading_stats_month_clear(&archived);
        if (!ok) {
            s_history_read_error = true;
            reading_stats_book_detail_clear(&s_book_detail);
            return false;
        }
    }
    s_book_detail.book.reading_days = (uint16_t)s_book_detail.day_count;
    return true;
}

const char *app_reading_journal_open_book_path(void) {
    if (!s_book_detail.valid || !s_book_detail.file_exists) return NULL;
    const reading_stats_book_t *book = &s_book_detail.book;
    uint32_t size = 0;
    s_book_detail.file_exists = tf_card_mounted() && regular_file_size(book->path, &size) &&
                                reading_journal_book_id(book->path, size) == book->book;
    return s_book_detail.file_exists ? book->path : NULL;
}

esp_err_t app_reading_journal_backup_write(FILE *file) {
    // 历史统计统一存 TF 卡 .readpico/reading-stats/，配置备份写入 0 占位以兼容旧格式。
    // Full stats live on TF .readpico/reading-stats/; write a 0 marker for backup format compatibility.
    return fputc(0, file) == EOF ? ESP_FAIL : ESP_OK;
}

static bool restore_legacy_backup(const reading_stats_month_t *legacy, const reading_streak_t *streak) {
    (void)poll_at(wall_ms(), true, false);
    if (!s_card_ready || !s_loaded || !app_reading_journal_flush() || !txn_begin(&s_replay_pending)) return false;
    reading_journal_model_t candidate = {0};
    reading_stats_month_t target = {0};
    bool has_rows = legacy->records != NULL;
    bool ok = clone_index(&candidate, &s_model) &&
              (!has_rows || load_known_month(&s_model, legacy->month, &target)) &&
              reading_stats_import_legacy(&candidate, &target, legacy, streak, &s_today);
    if (!txn_commit(&candidate, ok && (!has_rows || txn_stage_month(&target)), &s_replay_pending)) {
        reading_journal_clear(&candidate);
        reading_stats_month_clear(&target);
        s_storage_error = true;
        return false;
    }
    if (has_rows && target.month == s_model.active.month) {
        candidate.active = target;
        memset(&target, 0, sizeof(target));
    } else {
        candidate.active = s_model.active;
        memset(&s_model.active, 0, sizeof(s_model.active));
    }
    if (has_rows && target.month && s_viewed_month.month == target.month) {
        reading_stats_month_clear(&s_viewed_month);
        s_viewed_month = target;
        memset(&target, 0, sizeof(target));
    }
    reading_stats_month_clear(&target);
    reading_stats_book_detail_clear(&s_book_detail);
    reading_journal_clear(&s_model);
    s_model = candidate;
    s_storage_error = s_replay_pending;
    return !s_storage_error;
}

esp_err_t app_reading_journal_backup_read(FILE *file, bool apply, bool *needs_volume) {
    (void)needs_volume;
    int present = fgetc(file);
    if (present == 0) return ESP_OK;
    uint8_t header[8];
    if (present != 1 || fread(header, 1, sizeof(header), file) != sizeof(header) || memcmp(header, "KJR2", 4))
        return ESP_ERR_INVALID_RESPONSE;
    size_t length = (size_t)header[4] | ((size_t)header[5] << 8) | ((size_t)header[6] << 16) | ((size_t)header[7] << 24);
    if (length < 68 || length > READING_JOURNAL_FILE_LIMIT) return ESP_ERR_INVALID_RESPONSE;
    uint8_t *bytes = heap_caps_malloc(length, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!bytes) return ESP_ERR_NO_MEM;
    memcpy(bytes, header, sizeof(header));
    reading_stats_month_t restored_month = {0};
    reading_streak_t restored_streak = {0};
    bool valid = fread(bytes + sizeof(header), 1, length - sizeof(header), file) == length - sizeof(header) &&
                 reading_journal_decode_legacy(&restored_month, &restored_streak, NULL, bytes, length);
    free(bytes);
    if (!valid) return ESP_ERR_INVALID_RESPONSE;
    bool ok = !apply || restore_legacy_backup(&restored_month, &restored_streak);
    reading_stats_month_clear(&restored_month);
    return ok ? ESP_OK : ESP_FAIL;
}

const reading_journal_model_t *app_reading_journal_model(void) { return &s_model; }

const reading_stats_month_t *app_reading_journal_month(uint32_t ym) {
    if (!ym || ym == s_model.active.month) return &s_model.active;
    if (s_tail_month.month == ym) return &s_tail_month;
    if (s_viewed_month.month == ym) return &s_viewed_month;
    return NULL;
}

const reading_stats_book_detail_t *app_reading_journal_book_detail(void) { return &s_book_detail; }
const reading_journal_date_t *app_reading_journal_today(void) { return &s_today; }
bool app_reading_journal_card_ready(void) { return s_card_ready; }

const char *app_reading_journal_notice(void) {
    if (!s_card_ready) return "未检测到存储卡";
    if (!s_today.serial) return "请先校准日期和时间";
    if (s_history_read_error) return "TF 卡读取失败，请检查存储卡";
    if (s_capacity_error) return "记录空间不足，部分记录未保存";
    if (s_storage_error) return "记录暂未保存，请检查存储卡";
    return "";
}
