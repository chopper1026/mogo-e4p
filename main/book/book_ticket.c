/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：锁屏票根从持久进度与真实阅读计数生成；没有可靠时钟时不编造今日数据。
 * 支持邮票、信封、横腰封、竖腰封共 10 款矢量样式，背景可选保留锁屏前画面或铺满最近书籍封面。
 * English: Build the ticket from persisted progress and measured reading data; omit daily data without a valid clock.
 * Supports 10 vector styles (stamps, wax-sealed envelope, horizontal/vertical obis) over the current frame or a full-screen book cover.
 * 用户修订：锁屏入口统一系统字体，截短测量须与实际界面字体及字号一致；移除旧裁纸缺口样式并由用户自选 10 款新样式。
 * User revision: lock entry selects the system face; truncation must measure the actual UI face and size; retire the legacy scalloped face in favor of 10 user-selectable styles.
 */
#include "../ui/ui_locale.h"
#include "../time/device_zone.h"
#include "book_ticket.h"
#include "book_ticket_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include "book_cover.h"
#include "book_excerpt.h"
#include "book_metadata.h"
#include "book_progress.h"
#include "book_store.h"
#include "book_title.h"
#include "memory_manager.h"
#include "settings.h"
#include "epdiy.h"
#include "esp_heap_caps.h"
#include "nvs.h"
#include "device_power.h"
#include "ttf_font.h"
#include "ui_kit.h"
#include "ui_image_dither.h"

#define TICKET_MAGIC UINT32_C(0x52505431)
typedef struct {
    uint32_t magic, day;
    uint64_t total_seconds, today_seconds;
    uint32_t total_turns, today_turns;
} ticket_stats_t;
#define TICKET_HEAT_MAGIC UINT32_C(0x52504831)
typedef struct {
    uint32_t magic;
    uint32_t day[30];
    uint32_t seconds[30];
} ticket_heat_t;
#define TICKET_MONTH_MAGIC UINT32_C(0x52504832)
typedef struct { uint32_t magic, day[32], seconds[32]; } ticket_month_t;
static void month_load(nvs_handle_t h, ticket_month_t *out) {
    size_t len = sizeof(*out);
    if (nvs_get_blob(h, "heat32", out, &len) == ESP_OK && len == sizeof(*out) && out->magic == TICKET_MONTH_MAGIC) return;
    memset(out, 0, sizeof(*out)); out->magic = TICKET_MONTH_MAGIC;
    ticket_heat_t old = {0}; len = sizeof(old);
    if (nvs_get_blob(h, "heatmap", &old, &len) != ESP_OK || len != sizeof(old) || old.magic != TICKET_HEAT_MAGIC) return;
    for (unsigned i = 0; i < 30; ++i) if (old.day[i] && old.day[i] % 30 == i) {
        unsigned slot = old.day[i] % 32;
        if (out->day[slot] < old.day[i]) { out->day[slot] = old.day[i]; out->seconds[slot] = old.seconds[i]; }
    }
}
static uint32_t local_day(void) {
    time_t now = time(NULL);
    if (now < 1704067200) {
        const pmu_snapshot_t *pmu = device_power_get();
        if (pmu && pmu->time_synced && pmu->unix_sec >= 1704067200) now = pmu->unix_sec;
    }
    if (now < 1704067200) return 0;
    return (uint32_t)(device_local_seconds(now) / 86400);
}
static void stats_load(ticket_stats_t *out) {
    memset(out, 0, sizeof(*out));
    nvs_handle_t h;
    if (nvs_open("rp_ticket", NVS_READONLY, &h) != ESP_OK) return;
    size_t len = sizeof(*out);
    esp_err_t err = nvs_get_blob(h, "stats", out, &len);
    nvs_close(h);
    if (err != ESP_OK || len != sizeof(*out) || out->magic != TICKET_MAGIC) memset(out, 0, sizeof(*out));
}
uint32_t book_ticket_day(void) { return local_day(); }
esp_err_t book_ticket_record(uint32_t seconds, uint32_t turns) {
    return book_ticket_record_day(seconds, turns, local_day());
}
esp_err_t book_ticket_record_day(uint32_t seconds, uint32_t turns, uint32_t day) {
    if (!seconds && !turns) return ESP_OK;
    ticket_stats_t stats; stats_load(&stats);
    stats.magic = TICKET_MAGIC;
    if (day && stats.day != day) { stats.day = day; stats.today_seconds = 0; stats.today_turns = 0; }
    stats.total_seconds += seconds;
    stats.total_turns += turns;
    if (day) { stats.today_seconds += seconds; stats.today_turns += turns; }
    nvs_handle_t h;
    esp_err_t err = nvs_open("rp_ticket", NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, "stats", &stats, sizeof(stats));
    if (err == ESP_OK && day && seconds) {
        // 先迁移旧环，再同时维护两个环，保留降级兼容。/ Migrate before updating both rings, preserving downgrade compatibility.
        ticket_month_t month; month_load(h, &month);
        unsigned mslot = day % 32;
        if (month.day[mslot] != day) { month.day[mslot] = day; month.seconds[mslot] = 0; }
        uint32_t previous = month.seconds[mslot];
        month.seconds[mslot] = UINT32_MAX - previous < seconds ? UINT32_MAX : previous + seconds;
        err = nvs_set_blob(h, "heat32", &month, sizeof(month));
        ticket_heat_t heat = {0};
        size_t len = sizeof(heat);
        if (nvs_get_blob(h, "heatmap", &heat, &len) != ESP_OK ||
            len != sizeof(heat) || heat.magic != TICKET_HEAT_MAGIC) {
            memset(&heat, 0, sizeof(heat));
            heat.magic = TICKET_HEAT_MAGIC;
        }
        unsigned slot = day % 30;
        if (heat.day[slot] != day) { heat.day[slot] = day; heat.seconds[slot] = 0; }
        uint32_t old = heat.seconds[slot];
        heat.seconds[slot] = UINT32_MAX - old < seconds ? UINT32_MAX : old + seconds;
        if (err == ESP_OK) err = nvs_set_blob(h, "heatmap", &heat, sizeof(heat));
    }
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}
bool book_ticket_recent_days(uint32_t seconds[30]) {
    if (!seconds) return false;
    memset(seconds, 0, 30 * sizeof(*seconds));
    uint32_t today = local_day();
    if (!today) return false;
    nvs_handle_t h;
    if (nvs_open("rp_ticket", NVS_READONLY, &h) != ESP_OK) return true;
    ticket_heat_t heat = {0};
    size_t len = sizeof(heat);
    esp_err_t err = nvs_get_blob(h, "heatmap", &heat, &len);
    nvs_close(h);
    if (err != ESP_OK || len != sizeof(heat) || heat.magic != TICKET_HEAT_MAGIC) return true;
    for (unsigned i = 0; i < 30; ++i) {
        uint32_t day = today - (29 - i);
        unsigned slot = day % 30;
        if (heat.day[slot] == day) seconds[i] = heat.seconds[slot];
    }
    return true;
}
bool book_ticket_month_days(int year, int month, uint32_t seconds[31]) {
    if (!seconds) return false;
    memset(seconds, 0, 31*sizeof(*seconds));
    uint32_t today = local_day();
    if (!today || year < 2024 || year > 9999 || month < 1 || month > 12) return false;
    time_t timestamp = (time_t)today * 86400;
    struct tm date = {0}; gmtime_r(&timestamp, &date);
    if (date.tm_year+1900 != year || date.tm_mon+1 != month) return false;
    nvs_handle_t h;
    if (nvs_open("rp_ticket", NVS_READONLY, &h) != ESP_OK) return true;
    ticket_month_t heat; month_load(h, &heat); nvs_close(h);
    uint32_t first = today-(date.tm_mday-1);
    for (int i=0; i<date.tm_mday; ++i) {
        uint32_t day=first+i; unsigned slot=day%32;
        if (heat.day[slot]==day) seconds[i]=heat.seconds[slot];
    }
    return true;
}
static bool cover_load_list_cache(const char *path, const char *title, const char *author,
                                  uint8_t gray[BOOK_COVER_W * BOOK_COVER_H]) {
    unsigned width = 0, height = 0;
    // 列表缓存已经是灰阶封面；票根只把它居中放回固定画布，不触发 EPUB 解码。
    // The list cache is already grayscale; center it on the fixed ticket canvas without decoding the EPUB.
    if (!book_cover_load_list_gray(path, title, author, gray, false, NULL, &width, &height) ||
        !width || !height || width > BOOK_COVER_W || height > BOOK_COVER_H) return false;
    if (width == BOOK_COVER_W && height == BOOK_COVER_H) return true;
    const unsigned left = (BOOK_COVER_W - width) / 2u;
    const unsigned top = (BOOK_COVER_H - height) / 2u;
    for (unsigned y = height; y-- > 0;) {
        memmove(gray + (top + y) * BOOK_COVER_W + left, gray + y * width, width);
    }
    for (unsigned y = 0; y < BOOK_COVER_H; ++y) {
        uint8_t *row = gray + y * BOOK_COVER_W;
        if (y < top || y >= top + height) memset(row, UI_GRAY_WHITE, BOOK_COVER_W);
        else {
            memset(row, UI_GRAY_WHITE, left);
            memset(row + left + width, UI_GRAY_WHITE, BOOK_COVER_W - left - width);
        }
    }
    return true;
}
static uint8_t *cover_load(const char *path, const char *title, const char *author) {
    uint8_t *gray = mm_alloc(MM_OWNER_FILE_JOB, MM_POOL_PSRAM, BOOK_COVER_W * BOOK_COVER_H, 0, 0);
    // 书内高清封面不可用时回退至书架封面缓存，不在该回退路径重复解码大 EPUB。
    // Fall back to the shelf cover cache when embedded hi-res decode is unavailable.
    if (gray && !book_cover_load_gray(path, title, author, gray, false, NULL) &&
        !cover_load_list_cache(path, title, author, gray)) {
        mm_free(gray);
        gray = NULL;
    }
    return gray;
}
static bool style_uses_inset_cover(uint8_t style) {
    switch (style) {
        case APP_TICKET_STYLE_OBI_H_CLASSIC:
        case APP_TICKET_STYLE_OBI_H_SLIM:
        case APP_TICKET_STYLE_OBI_V_CLASSIC:
        case APP_TICKET_STYLE_OBI_V_SPLIT:
            return false;
        default:
            return true;
    }
}

// UI 线程仅保留一本书的原始灰度输出，方向、对比度、抖动和动态文字仍逐次合成。
// Keep one book's untinted gray outputs on the UI thread. Apply rotation, contrast, dithering and live text per draw.
typedef struct {
    char path[288];
    int64_t size, mtime;
    unsigned revision;
    bool bg_tried, inset_tried;
    uint8_t *bg_gray, *inset_gray;
    unsigned bg_w, bg_h, inset_w, inset_h;
} ticket_cover_cache_t;
static ticket_cover_cache_t s_cover_cache;
static bool s_picker_active;

void book_ticket_cache_clear(void) {
    mm_free(s_cover_cache.bg_gray);
    mm_free(s_cover_cache.inset_gray);
    s_cover_cache = (ticket_cover_cache_t){0};
}

static void decode_embedded_covers(ticket_cover_cache_t *c, bool need_bg, bool need_inset) {
    const char *path = c->path;
    const size_t reserve = 1536u * 1024u;
    size_t available = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (available <= reserve) return;
    size_t budget = available - reserve, raw_bytes = 0;
    if (budget > 4u * 1024u * 1024u) budget = 4u * 1024u * 1024u;
    uint8_t *raw = NULL;
    bool png = false;
    unsigned sw = 0, sh = 0;
    if (book_metadata_cover_bounded(path, &raw, &raw_bytes, &png, budget) != ESP_OK ||
        !book_image_dimensions(raw, raw_bytes, png, &sw, &sh) || !sw || !sh) {
        free(raw);
        return;
    }
    uint8_t *bg = NULL, *inset = NULL;
    unsigned bg_w = 0, bg_h = 0, iw = 0, ih = 0;
    if (need_bg) {
        bg_w = UI_LOCK_WIDTH;
        bg_h = UI_LOCK_HEIGHT;
        bg = mm_alloc(MM_OWNER_UI_CACHE, MM_POOL_PSRAM, (size_t)bg_w * bg_h, 0, reserve);
    }
    if (need_inset) {
        // 票内封面按原比例解码至最高 512×684（不放大原图），保留清晰封面细节。
        // Decode inset cover at native aspect up to 512x684 without upscaling for crisp detail.
        const unsigned max_w = 512u, max_h = 684u;
        iw = sw < max_w ? sw : max_w;
        ih = sh < max_h ? sh : max_h;
        if ((uint64_t)sw * ih > (uint64_t)sh * iw) ih = (unsigned)((uint64_t)sh * iw / sw);
        else iw = (unsigned)((uint64_t)sw * ih / sh);
        if (!iw) iw = 1;
        if (!ih) ih = 1;
    }

    // 只共享解码后的源图，两幅图仍各自裁切取样。共享失败时恢复先背景后插图的内存顺序。
    // Share only the decoded source. Keep independent crops and retry background first at the original memory peak.
    if (bg && need_inset) {
        inset = mm_alloc(MM_OWNER_UI_CACHE, MM_POOL_PSRAM, (size_t)iw * ih, 0, reserve);
        if (inset && !image_try_grayscale_pair(raw, raw_bytes, png,
                                              (image_gray_output_t){bg, bg_w, bg_h},
                                              (image_gray_output_t){inset, iw, ih})) {
            mm_free(inset);
            inset = NULL;
        }
    }
    if (bg && !inset && !book_image_grayscale(raw, raw_bytes, png, bg_w, bg_h, bg)) {
        mm_free(bg);
        bg = NULL;
    }
    if (need_inset && !inset) {
        inset = mm_alloc(MM_OWNER_UI_CACHE, MM_POOL_PSRAM, (size_t)iw * ih, 0, reserve);
        if (inset && !book_image_grayscale(raw, raw_bytes, png, iw, ih, inset)) {
            mm_free(inset);
            inset = NULL;
        }
    }
    free(raw);
    struct stat after;
    if (stat(path, &after) || !S_ISREG(after.st_mode) || after.st_size != c->size ||
        after.st_mtime != c->mtime || book_store_revision() != c->revision) {
        // 补图期间书源失效，之前命中的另一幅也不可用。/ A changed source also invalidates the previously cached plane.
        mm_free(bg);
        mm_free(inset);
        book_ticket_cache_clear();
        return;
    }
    if (bg) {
        c->bg_gray = bg;
        c->bg_w = bg_w;
        c->bg_h = bg_h;
    }
    if (inset) {
        c->inset_gray = inset;
        c->inset_w = iw;
        c->inset_h = ih;
    }
}

static void retain_lock_covers(bool keep, bool need_inset) {
    // 批量预览可跳过失败项，实际锁屏始终重试。仅在内存充足时保留成功输出。
    // Skip failed attempts only within a preview batch. Retain successful outputs only with ample headroom.
    ticket_cover_cache_t *c = &s_cover_cache;
    if (!need_inset) {
        mm_free(c->inset_gray);
        c->inset_gray = NULL;
        c->inset_w = c->inset_h = 0;
    }
    if (!keep || (!c->bg_gray && !c->inset_gray) ||
        heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) < 4u * 1024u * 1024u) {
        book_ticket_cache_clear();
        return;
    }
    c->bg_tried = c->bg_gray != NULL;
    c->inset_tried = c->inset_gray != NULL;
}

void book_ticket_cache_begin(void) {
    s_picker_active = true;
}

void book_ticket_cache_end(bool keep_for_lock) {
    s_picker_active = false;
    retain_lock_covers(keep_for_lock, style_uses_inset_cover((uint8_t)app_settings_ticket_style()));
}

static void prepare_covers(const char *path, const struct stat *st, bool bg, bool inset, bool standby) {
    ticket_cover_cache_t *c = &s_cover_cache;
    const unsigned revision = book_store_revision();
    if (strcmp(c->path, path) || c->size != st->st_size || c->mtime != st->st_mtime ||
        c->revision != revision) {
        book_ticket_cache_clear();
        snprintf(c->path, sizeof(c->path), "%s", path);
        c->size = st->st_size;
        c->mtime = st->st_mtime;
        c->revision = revision;
    }
    const bool fetch_bg = bg && !c->bg_gray && (standby || !c->bg_tried);
    const bool fetch_inset = inset && !c->inset_gray && (standby || !c->inset_tried);
    if (!fetch_bg && !fetch_inset) return;
    c->bg_tried |= fetch_bg;
    c->inset_tried |= fetch_inset;
    decode_embedded_covers(c, fetch_bg, fetch_inset);
}

// 原生竖屏每两行对应同一物理字节。按列分块，避免跨整屏反复读改写 PSRAM。
// Two portrait rows share a physical byte. Tile columns to avoid read-modify-write traffic across the entire frame.
static bool cover_pack_portrait(uint8_t *fb, const uint8_t *gray, uint8_t contrast) {
    const int rotation = epd_get_rotation();
    if (epd_width() != UI_LOCK_HEIGHT || epd_height() != UI_LOCK_WIDTH ||
        (rotation != EPD_ROT_INVERTED_PORTRAIT && rotation != EPD_ROT_PORTRAIT)) return false;
    const bool reverse = rotation == EPD_ROT_PORTRAIT;
    uint8_t (*levels)[256] = mm_alloc(MM_OWNER_FILE_JOB, MM_POOL_PSRAM, 16 * 256, 0, 0);
    if (!levels) return false;
    // 查表保留逻辑坐标的 Bayer 相位，反向时交换半字节。
    // Preserve the logical Bayer phase and swap nibbles for the opposite orientation.
    for (int phase = 0; phase < 16; ++phase) {
        const int x = phase & 3, y = phase >> 2;
        const bool high = (y & 1) != reverse;
        for (int g = 0; g < 256; ++g) {
            uint8_t value = ui_image_dither_gray(ui_image_cover_tone(g, contrast), x, y);
            levels[phase][g] = high ? value & 0xf0 : value >> 4;
        }
    }
    const int stride = UI_LOCK_HEIGHT / 2;
    for (int left = 0; left < UI_LOCK_WIDTH; left += 32) {
        const int end = left + 32 < UI_LOCK_WIDTH ? left + 32 : UI_LOCK_WIDTH;
        for (int y = 0; y < UI_LOCK_HEIGHT; y += 2) {
            const uint8_t *top = gray + (size_t)y * UI_LOCK_WIDTH;
            const uint8_t *bottom = top + UI_LOCK_WIDTH;
            const int col = reverse ? stride - 1 - y / 2 : y / 2;
            const int phase = (y & 3) * 4;
            for (int x = left; x < end; ++x) {
                const int row = reverse ? x : UI_LOCK_WIDTH - 1 - x;
                const int i = phase + (x & 3);
                fb[row * stride + col] = levels[i][top[x]] | levels[i + 4][bottom[x]];
            }
        }
    }
    mm_free(levels);
    return true;
}

static void cover_background_draw(uint8_t *fb, const uint8_t *gray, unsigned w, unsigned h) {
    if (!gray || !w || !h) {
        ui_fill_rect_fast((EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT}, 0xb0, fb);
        return;
    }
    const uint8_t contrast = app_settings_system_contrast();
    if (w == UI_LOCK_WIDTH && h == UI_LOCK_HEIGHT) {
        if (cover_pack_portrait(fb, gray, contrast)) return;
        // 原生 684×1216 灰阶封面逐像素直绘，不做二次缩放。
        // Paint native 684x1216 grayscale cover 1:1 without secondary resampling.
        for (int y = 0; y < UI_LOCK_HEIGHT; ++y) {
            const uint8_t *row = gray + (size_t)y * UI_LOCK_WIDTH;
            for (int x = 0; x < UI_LOCK_WIDTH; ++x) {
                const uint8_t tone = ui_image_cover_tone(row[x], contrast);
                epd_draw_pixel(x, y, ui_image_dither_gray(tone, x, y), fb);
            }
        }
        return;
    }
    int crop_x = 0, crop_y = 0, crop_w = (int)w, crop_h = (int)h;
    if ((int64_t)w * UI_LOCK_HEIGHT > (int64_t)h * UI_LOCK_WIDTH) {
        crop_w = (int)((int64_t)h * UI_LOCK_WIDTH / UI_LOCK_HEIGHT);
        if (crop_w < 1) crop_w = 1;
        crop_x = ((int)w - crop_w) / 2;
    } else {
        crop_h = (int)((int64_t)w * UI_LOCK_HEIGHT / UI_LOCK_WIDTH);
        if (crop_h < 1) crop_h = 1;
        crop_y = ((int)h - crop_h) / 2;
    }
    const uint8_t *window = gray + (size_t)crop_y * w + (size_t)crop_x;
    const image_gray_axis_t xs = image_gray_axis(crop_w, UI_LOCK_WIDTH);
    const image_gray_axis_t ys = image_gray_axis(crop_h, UI_LOCK_HEIGHT);
    for (int y = 0; y < UI_LOCK_HEIGHT; ++y) {
        const image_gray_row_t row = image_gray_row(window, w, ys, y);
        for (int x = 0; x < UI_LOCK_WIDTH; ++x) {
            const uint8_t tone = ui_image_cover_tone(image_gray_sample(row, xs, x), contrast);
            epd_draw_pixel(x, y, ui_image_dither_gray(tone, x, y), fb);
        }
    }
}
static book_ticket_live_t s_live;

void book_ticket_set_live(const book_ticket_live_t *live) {
    if (!live || !live->active || !live->path[0]) {
        memset(&s_live, 0, sizeof(s_live));
        return;
    }
    s_live = *live;
    s_live.path[sizeof(s_live.path) - 1] = '\0';
}

bool book_ticket_live_path(char *out, size_t cap) {
    if (!out || cap == 0) return false;
    out[0] = '\0';
    if (!s_live.active || !s_live.path[0]) return false;
    size_t len = strlen(s_live.path);
    if (len >= cap) return false;
    memcpy(out, s_live.path, len + 1);
    return true;
}

static bool render_ticket(uint8_t *fb, bool cover_background, uint8_t style, bool standby) {
    char path[288];
    const bool use_live_path = book_ticket_live_path(path, sizeof(path));
    if (!use_live_path && !book_progress_last_path(path, sizeof(path))) {
        book_ticket_cache_clear();
        return false;
    }
    struct stat st;
    bool file_valid = stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size >= 0 &&
                      (uint64_t)st.st_size <= UINT32_MAX;
    book_progress_t progress = {0};
    bool progress_valid = false;
    // 延迟落盘窗口内直接复用阅读内存快照，避免出图前先读写内部 Flash 进度桶。
    // Reuse the live reader snapshot during deferred lock persistence to avoid pre-present flash reads/writes.
    if (use_live_path && file_valid && (uint32_t)st.st_size == s_live.file_size) {
        progress.file_size = s_live.file_size;
        progress.chapter = s_live.chapter;
        progress.pct = s_live.pct;
        progress_valid = true;
    } else if (file_valid) {
        progress_valid = book_progress_load(path, st.st_size, &progress);
    }

    book_ticket_data_t data;
    memset(&data, 0, sizeof(data));
    // 优先采用用户手动重命名或书内真实元数据书名（EPUB/MOBI/AZW3），仅在无元数据书名（如 TXT）时回退文件名。
    // Prefer explicit user rename or embedded metadata title (EPUB/MOBI/AZW3), falling back to filename (e.g. TXT) only when absent.
    if (book_metadata_supported(path)) {
        char meta_title[256] = {0};
        if ((book_metadata_cached(path, meta_title, sizeof(meta_title), data.author, sizeof(data.author)) != ESP_OK ||
             !meta_title[0]) && file_valid) {
            (void)book_metadata_read(path, meta_title, sizeof(meta_title), data.author, sizeof(data.author));
        }
        book_title_clean_import(meta_title);
        if (meta_title[0]) snprintf(data.title, sizeof(data.title), "%s", meta_title);
    }
    char renamed[sizeof(data.title)] = {0};
    if (book_title_get(path, renamed, sizeof(renamed)) && renamed[0]) {
        snprintf(data.title, sizeof(data.title), "%s", renamed);
    }
    if (!data.title[0] && !book_title_from_path(path, data.title, sizeof(data.title))) {
        snprintf(data.title, sizeof(data.title), "%s", ui_tr("未命名"));
    }
    (void)book_excerpt_load(path, data.excerpt);

    data.has_progress = progress_valid;
    data.chapter = progress_valid ? (unsigned)progress.chapter + 1u : 0u;
    data.pct = progress_valid ? (progress.pct > 100u ? 100u : (unsigned)progress.pct) : 0u;

    ticket_stats_t stats;
    stats_load(&stats);
    uint32_t day = local_day();
    if (s_live.active && (s_live.pending_seconds || s_live.pending_turns)) {
        if (day && stats.day != day) {
            stats.day = day;
            stats.today_seconds = 0;
            stats.today_turns = 0;
        }
        stats.total_seconds += s_live.pending_seconds;
        stats.total_turns += s_live.pending_turns;
        if (day) {
            stats.today_seconds += s_live.pending_seconds;
            stats.today_turns += s_live.pending_turns;
        }
    }
    if (day) {
        time_t civil = (time_t)day * 86400;
        struct tm tm = {0};
        gmtime_r(&civil, &tm);
        data.has_date = true;
        unsigned y = (tm.tm_year + 1900 >= 0 && tm.tm_year + 1900 <= 9999) ? (unsigned)(tm.tm_year + 1900) : 0u;
        unsigned m = (tm.tm_mon >= 0 && tm.tm_mon < 12) ? (unsigned)(tm.tm_mon + 1) : 1u;
        unsigned dd = (tm.tm_mday >= 1 && tm.tm_mday <= 31) ? (unsigned)tm.tm_mday : 1u;
        data.year = (int)y;
        data.month = (int)m;
        data.mday = (int)dd;
        snprintf(data.date_str, sizeof(data.date_str), "%04u.%02u.%02u", y, m, dd);
        snprintf(data.date_compact, sizeof(data.date_compact), "%04u-%02u%02u", y, m, dd);
    }
    data.has_today = day && stats.day == day;
    if (data.has_today) {
        data.today_min = (unsigned long long)(stats.today_seconds / 60);
        data.today_turns = (unsigned)stats.today_turns;
    }
    data.total_hours = (unsigned long long)(stats.total_seconds / 3600);
    data.total_min = (unsigned long long)((stats.total_seconds / 60) % 60);
    data.total_turns = (unsigned)stats.total_turns;

    data.has_days = book_ticket_recent_days(data.recent_days);
    if (data.has_days && s_live.active && s_live.pending_seconds) {
        uint32_t prev = data.recent_days[29];
        data.recent_days[29] = UINT32_MAX - prev < s_live.pending_seconds
                                   ? UINT32_MAX
                                   : prev + s_live.pending_seconds;
    }

    const bool need_inset = style_uses_inset_cover(style);
    const uint8_t *bg_ptr = NULL;
    unsigned bg_w = 0, bg_h = 0;
    const uint8_t *inset_ptr = NULL;
    unsigned inset_w = 0, inset_h = 0;
    uint8_t *fallback_gray = NULL;
    if (file_valid && book_metadata_supported(path) && (cover_background || need_inset)) {
        prepare_covers(path, &st, cover_background, need_inset, standby);
        if (cover_background) {
            bg_ptr = s_cover_cache.bg_gray;
            bg_w = s_cover_cache.bg_w;
            bg_h = s_cover_cache.bg_h;
        }
        if (need_inset) {
            inset_ptr = s_cover_cache.inset_gray;
            inset_w = s_cover_cache.inset_w;
            inset_h = s_cover_cache.inset_h;
        }
    } else if (!file_valid || !s_picker_active) {
        book_ticket_cache_clear();
    }
    if ((cover_background && !bg_ptr) || (need_inset && !inset_ptr)) {
        fallback_gray = cover_load(path, data.title, data.author);
        if (fallback_gray) {
            if (cover_background && !bg_ptr) {
                bg_ptr = fallback_gray;
                bg_w = BOOK_COVER_W;
                bg_h = BOOK_COVER_H;
            }
            if (need_inset && !inset_ptr) {
                inset_ptr = fallback_gray;
                inset_w = BOOK_COVER_W;
                inset_h = BOOK_COVER_H;
            }
        }
    }

    data.cover_gray = inset_ptr;
    data.cover_w = inset_w;
    data.cover_h = inset_h;
    data.cover_background = cover_background;
    data.contrast = app_settings_system_contrast();
    if (cover_background) cover_background_draw(fb, bg_ptr, bg_w, bg_h);
    book_ticket_style_draw(fb, style, &data);
    mm_free(fallback_gray);
    if (!s_picker_active) retain_lock_covers(standby && cover_background, need_inset);
    return true;
}

bool book_ticket_preview_style(uint8_t *fb, bool cover_background, uint8_t style) {
    return render_ticket(fb, cover_background, style, false);
}

bool book_ticket_preview(uint8_t *fb, bool cover_background) {
    return book_ticket_preview_style(fb, cover_background, (uint8_t)app_settings_ticket_style());
}

bool book_ticket_draw(uint8_t *fb, bool reader_background) {
    (void)reader_background;
    return render_ticket(fb, app_settings_ticket_background() == APP_TICKET_BACKGROUND_COVER,
                         (uint8_t)app_settings_ticket_style(), true);
}
