"""中文：验证系统升级重设计 UI、TF 卡两阶段更新日志持久化、追加进度、先反馈后下载和局部刷新边界。
English: Test redesigned upgrade UI, TF two-stage changelog persistence, additive progress,
presentation-before-download and refresh bounds.
SPDX-License-Identifier: Apache-2.0
"""
import os
from pathlib import Path
from refresh_test_support import area_boundary
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
settings = root / "main/apps/app_device_settings.c"


def function(name, source=settings):
    text = source.read_text()
    match = re.search(r"^(?:static )?[^\n]+\b" + name + r"\([^;{}]*?\)\s*\{", text, re.M)
    assert match, name
    start, at, depth, quote, escape = match.start(), match.end(), 1, None, False
    while depth:
        c = text[at]
        if quote:
            if escape:
                escape = False
            elif c == "\\":
                escape = True
            elif c == quote:
                quote = None
        elif text.startswith("//", at):
            at = text.find("\n", at)
            assert at != -1
            continue
        elif text.startswith("/*", at):
            at = text.index("*/", at + 2) + 2
            continue
        elif c in "\"'":
            quote = c
        elif c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
        at += 1
    return text[start:at]


unit_head = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "epdiy.h"
#include "ota_online.h"
#include "ota_history.h"
#include "assets/ui_icons.h"
#define ESP_ERR_NO_MEM 0x101
typedef enum {APP_REDRAW_NONE,APP_REDRAW_AREA,APP_REDRAW_PAGE,APP_REDRAW_FULL} app_redraw_t;
#define UI_GRAY_BLACK 0x00
#define UI_GRAY_WHITE 0xFF
#define UI_GRAY_LIGHT 0x90
#define UI_LOCK_WIDTH 684
#define UI_LOCK_HEIGHT 1216
#define READER_WIDTH UI_LOCK_WIDTH
#define UI_STATUS_TIME_PX 28
#define ui_tr(s) (s)

static uint8_t pixels[1216][684];
static bool append_only;
static int append_prev_width;
static unsigned erased_completed, paint_calls;
static int ui_text_last_percent;
static char last_drawn_notes[10][384];
static int drawn_note_count;
static bool capture_notes;

static uint8_t ui_read_pixel(const uint8_t *fb, int x, int y) {
    (void)fb;
    assert(x >= 0 && y >= 0 && x < 684 && y < 1216);
    return pixels[y][x] >> 4;
}
void epd_draw_pixel(int x, int y, uint8_t color, uint8_t *fb) {
    (void)fb;
    assert(x >= 0 && y >= 0 && x < 684 && y < 1216);
    if (append_only && color > 0x0F && y >= 506 && y < 518 && x >= 68 && x < 68 + append_prev_width)
        ++erased_completed;
    pixels[y][x] = color;
}
static EpdRect ui_inset_rect(EpdRect r, int d) {
    return (EpdRect){r.x + d, r.y + d, r.width - 2 * d, r.height - 2 * d};
}
static void ui_fill_rect_fast(EpdRect r, uint8_t color, uint8_t *fb) {
    (void)fb;
    assert(r.x >= 0 && r.y >= 0 && r.x + r.width <= 684 && r.y + r.height <= 1216);
    ++paint_calls;
    for (int y = r.y; y < r.y + r.height; ++y)
        for (int x = r.x; x < r.x + r.width; ++x)
            epd_draw_pixel(x, y, color, fb);
}
static void ui_fill_round_rect_raw(uint8_t *fb, EpdRect r, int radius, uint8_t color) {
    (void)radius;
    ui_fill_rect_fast(r, color, fb);
}
static void ui_draw_round_rect_raw(uint8_t *fb, EpdRect r, int radius, uint8_t color) {
    (void)fb; (void)radius; (void)color;
    assert(r.x >= 0 && r.y >= 0 && r.x + r.width <= 684 && r.y + r.height <= 1216);
}
static int ui_text_effective_px(int px) { return px + 2; }
static int ui_text_fixed_width_px(int px, const char *text) {
    int width = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p)
        if ((*p & 0xc0) != 0x80) width += *p < 128 ? px / 2 : px;
    return width;
}
static int ui_text_fit_px(int px, int width_limit, int height_limit, const char *text) {
    (void)height_limit;
    while (px > 14 && ui_text_fixed_width_px(px, text) > width_limit) --px;
    return px;
}
static void ui_text_title_bold_vc(uint8_t *fb, int x, int cy, int px, const char *text,
                                  const char *sample, enum EpdFontFlags align) {
    (void)fb; (void)sample; (void)px;
    if (x == 616 && cy == 463 && align == EPD_DRAW_ALIGN_RIGHT) ui_text_last_percent = atoi(text);
}
static void ui_text_title_ink_vc(uint8_t *fb, int x, int cy, int px, const char *text,
                                 const char *sample, enum EpdFontFlags align, uint8_t ink, uint8_t paper) {
    (void)fb; (void)sample; (void)align; (void)ink; (void)paper; (void)px;
    if (capture_notes && x == 66 && cy >= 518 && cy < 760 && drawn_note_count < 10) {
        snprintf(last_drawn_notes[drawn_note_count++], sizeof(last_drawn_notes[0]), "%s", text);
    }
}
'''

# Include ui_upgrade_view.h and ui_upgrade_view.c directly via #include with stubbed ui_kit.h/epdiy.h
unit_body = r'''
#include "ui_upgrade_view.h"

static pico_update_status_t s_update;
static uint32_t s_update_drawn_percent, s_update_drawn_at;
static pico_update_state_t s_update_drawn_state;
static bool s_update_drawn_busy, s_upgrade_offer_pending, s_upgrade_confirm, s_upgrade_online;
static ui_upgrade_mode_t s_upgrade_mode;
static ui_upgrade_progress_state_t s_upgrade_progress;
typedef enum { UPGRADE_JOB_NONE, UPGRADE_JOB_CHECK, UPGRADE_JOB_DOWNLOAD } upgrade_job_t;
static upgrade_job_t s_upgrade_job;
static char s_upgrade_notice[96];

#include "book/reader_book.h"
#include "book/reader_chrome.h"
static struct { reader_book_t book; } s_reader_session = { .book = { .title = "海边的信", .chapter_title = "chapter" } };
static int chrome_center;
static bool statusbar = true;
bool app_settings_reader_statusbar(void) { return statusbar; }
static int s_chrome_height[2] = { 80, 57 };
static bool s_chrome_visible[2] = { true, true };
static void reader_chrome_data(reader_chrome_data_t *data) { *data = (reader_chrome_data_t){ .title = s_reader_session.book.title }; }
void reader_chrome_draw_header(uint8_t *fb, const reader_chrome_data_t *data, int cy) {
    (void)fb;
    assert(!strcmp(data->title, s_reader_session.book.title));
    chrome_center = cy;
}

static bool hit(EpdRect r, int x, int y) { return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height; }
static unsigned cache_releases, starts;
static bool feedback_presented;
static esp_err_t start_error;
static pico_update_status_t backend_status;
static void app_home_cover_mode_changed(void) { assert(!cache_releases); ++cache_releases; }
static void app_book_cover_mode_changed(void) { assert(cache_releases == 1); ++cache_releases; }
esp_err_t pico_online_check(void) { assert(feedback_presented && cache_releases == 2); ++starts; return start_error; }
esp_err_t pico_online_download(void) { assert(feedback_presented && cache_releases == 2); ++starts; return start_error; }
void pico_online_get_status(pico_update_status_t *out) { *out = backend_status; }

#include "ui/ui_nav_layout.h"
#include "app.h"
static enum {
    SETTINGS_MAIN, SETTINGS_TEXT_EDIT, SETTINGS_BLUETOOTH, SETTINGS_BLE_SCAN, SETTINGS_SHELF_STYLE,
    SETTINGS_SYSTEM_FONT, SETTINGS_WALLPAPER, SETTINGS_AVATAR, SETTINGS_UPGRADE, SETTINGS_PIN_ENTRY,
    SETTINGS_READING_BG, SETTINGS_MEMORY, SETTINGS_LOCK_STYLE, SETTINGS_POWER_LOG
} s_page;
static bool s_upload_open;
static const EpdRect s_upload_area = { 50, 450, 584, 120 };
enum { SETTINGS_CONTENT_TOP = 160 };
typedef enum { E0470_TURN_RTL, E0470_TURN_LTR } e0470_turn_dir_t;
static bool s_tab_present_pending, s_tab_switch_water, s_input_settle, s_input_layout, s_scroll_present_pending, s_memory_present_pending;
static e0470_turn_dir_t s_tab_turn_dir;
static void memory_render_content(uint8_t *fb) { (void)fb; assert(false); }
static EpdRect memory_area_hint(app_ctx_t *ctx) { (void)ctx; assert(false); return (EpdRect){0}; }
static EpdRect display_rect_to_epd(EpdRect rect) { return rect; }
static EpdRect s_input_area;
typedef struct { int kind; } EpdWaveform;
static const EpdWaveform E0470_WAVEFORM = {0}, E0470_FOLLOW_WAVEFORM = {1};
app_main_refresh_mode_t app_settings_main_refresh_mode(void) { return APP_MAIN_REFRESH_NORMAL; }
static const EpdWaveform *display_main_normal_waveform(void) { return &E0470_WAVEFORM; }
enum EpdDrawMode { MODE_DU, MODE_GL16 };
enum EpdDrawError { EPD_DRAW_SUCCESS };
static int diff_pushes, full_pushes, render_calls;
static enum EpdDrawMode pushed_mode;
static EpdRect pushed_area;
static const EpdWaveform *pushed_waveform;
static void render(app_ctx_t *ctx, uint8_t *fb) { (void)ctx; (void)fb; ++render_calls; feedback_presented = true; }
static bool recovery_present(app_ctx_t *ctx, app_redraw_t redraw) { (void)ctx; (void)redraw; return false; }
static bool ui_reader_bg_settings_take_scroll_pending(void) { return false; }
static bool ui_lock_style_preview_open(void) { assert(false); return false; }
static bool ui_lock_style_preview_ready(void) { assert(false); return false; }
static bool ui_reader_bg_settings_file_preview_ready(void) { assert(false); return false; }
static enum EpdDrawError update_display_full_clean_once(void *hl) { (void)hl; assert(false); return EPD_DRAW_SUCCESS; }
static enum EpdDrawError update_display_full_clean_once_if_needed(void *hl) { (void)hl; assert(false); return EPD_DRAW_SUCCESS; }
static void display_main_transition_cancel(void) {}
static void guard_draw_result(void *hl, enum EpdDrawError error) { (void)hl; assert(error == EPD_DRAW_SUCCESS); }
static enum EpdDrawError update_display_area_diff_with(void *hl, const EpdWaveform *waveform, enum EpdDrawMode mode, EpdRect area) {
    (void)hl; ++diff_pushes; pushed_mode = mode; pushed_area = area; pushed_waveform = waveform; return EPD_DRAW_SUCCESS;
}
static enum EpdDrawError update_display_area_diff_padded(void *hl, const EpdWaveform *waveform, enum EpdDrawMode mode, EpdRect area, int pad_y, int pad_x) {
    (void)pad_y; (void)pad_x; return update_display_area_diff_with(hl, waveform, mode, area);
}
static enum EpdDrawError update_display_main_water_area(void *hl, EpdRect area, e0470_turn_dir_t dir) {
    (void)hl; (void)area; (void)dir; assert(false); return EPD_DRAW_SUCCESS;
}
static enum EpdDrawError update_display_area_full_with(void *hl, const EpdWaveform *waveform, enum EpdDrawMode mode, EpdRect area) {
    ++full_pushes; return update_display_area_diff_with(hl, waveform, mode, area);
}
'''

unit_body += area_boundary(root, detail_only=False)
unit_body += "static EpdRect ui_pinpad_full(void){return (EpdRect){0,0,684,1216};}\n"
for name in (
    "upgrade_percent", "upgrade_remember", "upgrade_status_redraw", "upgrade_progress_area",
    "draw_upgrade_progress_delta", "upgrade_schedule", "upgrade_start_pending", "settings_present",
):
    unit_body += function(name) + "\n"
unit_body += function("reader_view_header", root / "main/apps/reader_view.c") + "\n"
unit_body += function("draw_reader_header", root / "main/apps/app_book.c") + "\n"

unit_main = r'''
static void test_tf_history(void) {
    char date_buf[16];
    assert(ota_history_format_build_date("Dec 26 2026", date_buf, sizeof(date_buf)));
    assert(!strcmp(date_buf, "2026-12-26"));
    assert(ota_history_format_build_date("2026-12-29", date_buf, sizeof(date_buf)));
    assert(!strcmp(date_buf, "2026-12-29"));
    assert(!ota_history_format_build_date("BadDate", date_buf, sizeof(date_buf)));

    ota_history_t h;
    assert(!ota_history_load("1.3.9", "2026-12-26", &h) && !h.valid);

    pico_release_t rel = {0};
    snprintf(rel.version, sizeof(rel.version), "1.3.9");
    snprintf(rel.notes, sizeof(rel.notes), "优化系统升级界面与日志记录");
    assert(ota_history_stage(&rel, "2026-12-26", true));

    // 启动版本不匹配时不应覆盖或转正，且自动清理暂存文件。
    // Mismatched running version discards staged file without promoting.
    assert(!ota_history_load("1.3.8", "2026-12-20", &h) && !h.valid);
    struct stat st;
    assert(stat(OTA_HISTORY_DIR "/ota-history-next.bin", &st) != 0);

    // 重新暂存并在匹配的新版本下转正，日期为空时回退构建日期。
    // Re-stage with empty date and promote on matching version, falling back to build date.
    assert(ota_history_stage(&rel, "", true));
    assert(ota_history_load("1.3.9", "2026-12-26", &h));
    assert(h.valid && h.signed_verified && !strcmp(h.version, "1.3.9") && !strcmp(h.date, "2026-12-26"));
    assert(!strcmp(h.notes, "优化系统升级界面与日志记录"));
    assert(stat(OTA_HISTORY_DIR "/ota-history-next.bin", &st) != 0);
    assert(stat(OTA_HISTORY_DIR "/ota-history.bin", &st) == 0);

    // 模拟下一次升级回滚：暂存 1.3.10，但在 1.3.9 下启动 -> 必须保留既有 1.3.9 历史。
    // Simulate rollback on next update: stage 1.3.10 then boot 1.3.9 -> keep prior 1.3.9 history.
    pico_release_t rel2 = {0};
    snprintf(rel2.version, sizeof(rel2.version), "1.3.10");
    snprintf(rel2.notes, sizeof(rel2.notes), "未生效的新版本");
    assert(ota_history_stage(&rel2, "2026-12-29", false));
    assert(ota_history_load("1.3.9", "2026-12-26", &h));
    assert(h.valid && h.signed_verified && !strcmp(h.version, "1.3.9"));
    assert(stat(OTA_HISTORY_DIR "/ota-history-next.bin", &st) != 0);

    // 破坏正式历史文件 CRC 时安全返回无历史。
    // Corrupted CRC in history file fails closed.
    FILE *fp = fopen(OTA_HISTORY_DIR "/ota-history.bin", "r+b");
    assert(fp);
    assert(fseek(fp, 20, SEEK_SET) == 0);
    fputc(0xFF, fp);
    fclose(fp);
    assert(!ota_history_load("1.3.9", "2026-12-26", &h) && !h.valid);
}

static void test_view_and_hits(void) {
    uint8_t dummy_fb[4] = {0};
    pico_update_status_t st = { .state = PICO_UPDATE_LATEST, .busy = false };
    ota_history_t empty_hist = {0};
    ota_history_t valid_hist = {
        .valid = true, .signed_verified = true,
        .version = "1.3.9", .date = "2026-12-26",
        .notes = "1. 优化系统升级界面\n2. 支持查看最近一次更新日志",
    };
    ui_upgrade_view_t v = {
        .status = &st, .history = &empty_hist,
        .running_version = "1.3.9", .build_date = "2026-12-26",
        .mode = UI_UPGRADE_VIEW_MAIN, .confirm_online = true, .auto_ota = true, .signed_build = true,
    };

    // 空历史时点击历史卡片不触发打开。/ Empty history card is not clickable.
    assert(ui_upgrade_view_hit(&v, 342, 700) == UI_UPGRADE_ACT_NONE);
    assert(ui_upgrade_view_hit(&v, 342, 456) == UI_UPGRADE_ACT_CHECK);
    assert(ui_upgrade_view_hit(&v, 342, 950) == UI_UPGRADE_ACT_TOGGLE_AUTO);

    // 有历史时可点开完整日志页。/ Valid history card opens changelog view.
    v.history = &valid_hist;
    assert(ui_upgrade_view_hit(&v, 342, 700) == UI_UPGRADE_ACT_OPEN_HISTORY);
    ui_upgrade_progress_state_t prog = {0};
    ui_upgrade_view_draw(dummy_fb, &v, &prog);

    // 完整日志页命中。/ Full changelog view hit test.
    v.mode = UI_UPGRADE_VIEW_HISTORY;
    ui_upgrade_view_draw(dummy_fb, &v, &prog);
    assert(ui_upgrade_view_hit(&v, 342, 950) == UI_UPGRADE_ACT_CLOSE_HISTORY);
    assert(ui_upgrade_view_hit(&v, 100, 950) == UI_UPGRADE_ACT_NONE);

    // 下载态命中：取消下载、紧凑历史卡、下移自动检查卡。
    // Downloading state hits: Cancel, compact history card, shifted auto-check card.
    st.state = PICO_UPDATE_DOWNLOADING;
    st.busy = true;
    st.release.size = 1000;
    st.received = 570;
    snprintf(st.release.version, sizeof(st.release.version), "1.3.10");
    v.mode = UI_UPGRADE_VIEW_MAIN;
    assert(ui_upgrade_view_hit(&v, 520, 560) == UI_UPGRADE_ACT_CANCEL);
    assert(ui_upgrade_view_hit(&v, 342, 780) == UI_UPGRADE_ACT_OPEN_HISTORY);
    assert(ui_upgrade_view_hit(&v, 342, 980) == UI_UPGRADE_ACT_TOGGLE_AUTO);

    // 确认页渲染与按钮命中（含 6 行截断与省略号）。
    // Confirm view rendering and button hits (including 6-line truncation and ellipsis).
    st.state = PICO_UPDATE_AVAILABLE;
    st.busy = false;
    snprintf(st.release.notes, sizeof(st.release.notes),
             "1. 优化图文混排\n2. 支持滑动翻页\n3. 新增自动休眠\n4. 优化蓝牙翻页器\n5. 优化图标与界面\n6. 优化文件管理排版");
    v.mode = UI_UPGRADE_VIEW_CONFIRM;
    v.confirm_online = true;
    capture_notes = true; drawn_note_count = 0;
    ui_upgrade_view_draw(dummy_fb, &v, &prog);
    capture_notes = false;
    assert(drawn_note_count == 6 && !strcmp(last_drawn_notes[0], "1. 优化图文混排") && !strcmp(last_drawn_notes[5], "6. 优化文件管理排版"));

    EpdRect online_yes = ui_upgrade_confirm_button_rect(true, true);
    EpdRect online_no = ui_upgrade_confirm_button_rect(true, false);
    assert(hit(online_yes, 500, 935) && hit(online_no, 180, 935));
    assert(ui_upgrade_view_hit(&v, 500, 935) == UI_UPGRADE_ACT_CONFIRM_START);
    assert(ui_upgrade_view_hit(&v, 180, 935) == UI_UPGRADE_ACT_CONFIRM_LATER);
    assert(hit(ui_upgrade_confirm_button_rect(false, true), 500, 710) && !hit(ui_upgrade_confirm_button_rect(false, true), 500, 935));
}

int main(void) {
    test_tf_history();
    test_view_and_hits();

    uint8_t dummy_fb[4] = {0};
    s_update = (pico_update_status_t){ .state = PICO_UPDATE_CHECKING, .busy = true };
    s_upgrade_mode = UI_UPGRADE_VIEW_MAIN;
    upgrade_remember(0);
    s_upgrade_offer_pending = true;
    s_update.state = PICO_UPDATE_AVAILABLE;
    assert(upgrade_status_redraw(100) == APP_REDRAW_NONE && !s_upgrade_confirm);
    s_update.busy = false;
    assert(upgrade_status_redraw(200) == APP_REDRAW_PAGE && s_upgrade_confirm && s_upgrade_online &&
           s_upgrade_mode == UI_UPGRADE_VIEW_CONFIRM && !s_upgrade_offer_pending);
    s_upgrade_confirm = false;
    s_upgrade_mode = UI_UPGRADE_VIEW_MAIN;
    assert(upgrade_status_redraw(6000) == APP_REDRAW_NONE && !s_upgrade_confirm);

    s_update = (pico_update_status_t){ .state = PICO_UPDATE_CHECKING, .busy = true };
    upgrade_remember(0);
    s_upgrade_offer_pending = true;
    s_update.state = PICO_UPDATE_FAILED;
    assert(upgrade_status_redraw(100) == APP_REDRAW_NONE);
    s_update.busy = false;
    assert(upgrade_status_redraw(200) == APP_REDRAW_PAGE && !s_upgrade_offer_pending);

    // 增量进度测试：仅追加黑色像素、不擦除已完成段、不越出 ui_upgrade_progress_area()、不覆盖取消按钮。
    // Additive progress test: never erases completed black pixels, stays within progress area and outside Cancel.
    s_update = (pico_update_status_t){ .state = PICO_UPDATE_DOWNLOADING, .busy = true, .release = { .size = 1000 } };
    s_upgrade_mode = UI_UPGRADE_VIEW_MAIN;
    s_upgrade_progress = (ui_upgrade_progress_state_t){0};
    upgrade_remember(100);
    memset(pixels, 73, sizeof(pixels));
    s_update.received = 40;
    assert(upgrade_status_redraw(10000) == APP_REDRAW_NONE);
    s_update.received = 50;
    assert(upgrade_status_redraw(4999) == APP_REDRAW_NONE);
    assert(upgrade_status_redraw(5100) == APP_REDRAW_AREA);

    append_only = true;
    append_prev_width = 0;
    draw_upgrade_progress_delta(dummy_fb);
    assert(ui_text_last_percent == 5 && s_upgrade_progress.bar_width == 27 && !erased_completed);

    append_prev_width = s_upgrade_progress.bar_width;
    for (uint32_t now = 5101; now < 10100; ++now) {
        s_update.received = 500;
        assert(upgrade_status_redraw(now) == APP_REDRAW_NONE);
    }
    assert(upgrade_status_redraw(10100) == APP_REDRAW_AREA);
    draw_upgrade_progress_delta(dummy_fb);
    assert(ui_text_last_percent == 50 && s_upgrade_progress.bar_width == 274 && !erased_completed);

    append_prev_width = s_upgrade_progress.bar_width;
    s_update.received = 1000;
    assert(upgrade_status_redraw(15100) == APP_REDRAW_AREA);
    draw_upgrade_progress_delta(dummy_fb);
    assert(ui_text_last_percent == 100 && s_upgrade_progress.bar_width == 548 && !erased_completed);

    // 进度倒退时不重绘。/ Regressing progress never repaints.
    unsigned painted = paint_calls;
    s_update.received = 800;
    draw_upgrade_progress_delta(dummy_fb);
    assert(paint_calls == painted && !erased_completed);

    // 验证增量进度未改动进度区外及取消按钮区域的任何像素。
    // Verify delta progress never touched outside progress_area or inside the Cancel button.
    EpdRect area = upgrade_progress_area();
    for (int y = 0; y < 1216; ++y) {
        for (int x = 0; x < 684; ++x) {
            bool in_area = (x >= area.x && x < area.x + area.width && y >= area.y && y < area.y + area.height);
            bool in_cancel = (x >= 452 && x < 616 && y >= 538 && y < 590);
            if (!in_area || in_cancel) assert(pixels[y][x] == 73);
        }
    }
    append_only = false;

    // 浏览完整日志时暂停进度局刷，避免覆盖日志画面。
    // Suppress area progress redraw while viewing full changelog.
    s_upgrade_mode = UI_UPGRADE_VIEW_HISTORY;
    s_update.received = 1000;
    s_update_drawn_percent = 50;
    assert(upgrade_status_redraw(30000) == APP_REDRAW_NONE);
    s_upgrade_mode = UI_UPGRADE_VIEW_MAIN;

    s_update.state = PICO_UPDATE_READY;
    assert(upgrade_status_redraw(15101) == APP_REDRAW_NONE);
    s_update.busy = false;
    assert(upgrade_status_redraw(15102) == APP_REDRAW_PAGE);

    s_update.state = PICO_UPDATE_DOWNLOADING;
    s_update.busy = true;
    s_update.received = 0;
    upgrade_remember(UINT32_MAX - 2000);
    s_update.received = 60;
    assert(upgrade_status_redraw(2999) == APP_REDRAW_AREA);

    app_ctx_t ctx = {0};
    s_page = SETTINGS_UPGRADE;
    assert(!settings_present(&ctx, APP_REDRAW_NONE));
    assert(settings_present(&ctx, APP_REDRAW_PAGE) && diff_pushes == 1 && full_pushes == 0 && render_calls == 1);
    assert(pushed_mode == MODE_GL16 && pushed_waveform == &E0470_WAVEFORM && pushed_area.y == 0 && pushed_area.height == UI_NAV_REFRESH_END);
    assert(settings_present(&ctx, APP_REDRAW_AREA) && diff_pushes == 2 && full_pushes == 0 && render_calls == 1);
    assert(pushed_mode == MODE_DU && pushed_waveform == &E0470_FOLLOW_WAVEFORM &&
           pushed_area.x == area.x && pushed_area.y == area.y &&
           pushed_area.width == area.width && pushed_area.height == area.height);
    assert(!settings_present(&ctx, APP_REDRAW_FULL));

    for (int job = 0; job < 2; ++job) {
        feedback_presented = false; cache_releases = 0; unsigned started = starts;
        s_update = (pico_update_status_t){ .state = PICO_UPDATE_AVAILABLE };
        upgrade_schedule(job != 0, 42);
        assert(starts == started && !cache_releases && s_upgrade_job == (job ? UPGRADE_JOB_DOWNLOAD : UPGRADE_JOB_CHECK) && s_update.busy);
        assert(settings_present(&ctx, APP_REDRAW_PAGE));
        backend_status = s_update;
        assert(upgrade_start_pending() == APP_REDRAW_NONE && starts == started + 1 && s_upgrade_job == UPGRADE_JOB_NONE && cache_releases == 2);
    }
    cache_releases = 0; start_error = ESP_ERR_NO_MEM; backend_status.state = PICO_UPDATE_FAILED;
    snprintf(backend_status.message, sizeof(backend_status.message), "片内可用内存不足，请稍后重试");
    upgrade_schedule(true, 50);
    assert(upgrade_start_pending() == APP_REDRAW_PAGE && !s_update.busy && s_update.state == PICO_UPDATE_FAILED);
    assert(!strcmp(s_upgrade_notice, "片内可用内存不足，请稍后重试"));

    cache_releases = 0; backend_status.state = PICO_UPDATE_AVAILABLE;
    snprintf(backend_status.message, sizeof(backend_status.message), "发现新版本，可下载安装");
    upgrade_schedule(true, 60);
    assert(upgrade_start_pending() == APP_REDRAW_PAGE);
    assert(!strcmp(s_upgrade_notice, "内存不足，无法启动更新任务"));

    cache_releases = 0; start_error = ESP_FAIL;
    upgrade_schedule(false, 61);
    assert(upgrade_start_pending() == APP_REDRAW_PAGE);
    assert(!strcmp(s_upgrade_notice, "无法检查更新，请稍后重试"));

    cache_releases = 0;
    upgrade_schedule(true, 62);
    assert(upgrade_start_pending() == APP_REDRAW_PAGE);
    assert(!strcmp(s_upgrade_notice, "无法开始下载，请稍后重试"));

    // 局刷页眉只画内容，保留有无状态栏时的文字位置。
    // Local header refresh paints only the slots at their original centers.
    draw_reader_header(NULL); assert(chrome_center == 121);
    statusbar = false; draw_reader_header(NULL); assert(chrome_center == 41);
    s_chrome_visible[0] = false; chrome_center = -1; draw_reader_header(NULL); assert(chrome_center == -1);

    // UTF-8 日志折行边界检查。/ UTF-8 release-note wrapping bounds.
    const char *cursor = "\n\r;；  一；二;三\n四"; char line[384];
    for (int i = 0; i < 4; ++i) {
        assert(ui_upgrade_next_note_line(&cursor, line, sizeof(line), 24, 552));
        assert(strlen(line) == 3);
    }
    assert(!ui_upgrade_next_note_line(&cursor, line, sizeof(line), 24, 552));
    cursor = "中文😀AB"; char short_line[5];
    assert(ui_upgrade_next_note_line(&cursor, short_line, sizeof(short_line), 24, 552) && !strcmp(short_line, "中"));
    assert(ui_upgrade_next_note_line(&cursor, short_line, sizeof(short_line), 24, 552) && !strcmp(short_line, "文"));
    assert(ui_upgrade_next_note_line(&cursor, short_line, sizeof(short_line), 24, 552) && !strcmp(short_line, "😀"));
    assert(ui_upgrade_next_note_line(&cursor, short_line, sizeof(short_line), 24, 552) && !strcmp(short_line, "AB"));
    cursor = "中"; assert(!ui_upgrade_next_note_line(&cursor, line, 1, 24, 552));

    puts("PASS: TF two-stage OTA history (stage, promote, rollback protection, CRC rejection)");
    puts("PASS: redesigned 3-mode upgrade view, hit regions, additive progress never erases ink or Cancel");
    puts("PASS: render-before-worker, 5s/5% area-only progress, UTF-8 note wrap, reader header alignment");
    return 0;
}
'''

# 绘制回调只绘图，后台工作与 TF 读写不能在 render 中触发。
# Render is paint-only and cannot start background work or TF I/O.
render_body = function("render")
assert not any(
    name in render_body
    for name in ("pico_online_check(", "pico_online_download(", "upgrade_start_pending(",
                 "ota_history_load(", "ota_history_stage(")
)

with tempfile.TemporaryDirectory() as folder:
    folder_path = Path(folder)
    # Provide lightweight ui_kit.h stub in temp dir so ui_upgrade_view.c compiles directly
    stubs = folder_path / "stubs"
    stubs.mkdir()
    (stubs / "ui_kit.h").write_text("#pragma once\n")
    (stubs / "ui_locale.h").write_text("#pragma once\n#ifndef ui_tr\n#define ui_tr(s) (s)\n#endif\n")
    hist_dir = folder_path / "tf_readpico"

    # Embed ui_upgrade_view.c directly after unit_head so stubs resolve cleanly
    view_src = (root / "main/ui/ui_upgrade_view.c").read_text().replace(
        '#include "../assets/upgrade_icons.inc"',
        f'#include "{(root / "main/assets/upgrade_icons.inc").as_posix()}"',
    )
    source = folder_path / "test.c"
    binary = folder_path / "test"
    source.write_text(unit_head + "\n" + view_src + "\n" + unit_body + "\n" + unit_main)

    cc = os.environ.get("CC", "cc")
    cmd = [
        cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        f'-DOTA_HISTORY_DIR="{hist_dir.as_posix()}"',
        "-I" + str(stubs),
        "-I" + str(root / "tools/ui_gesture_stubs"),
        "-I" + str(root / "tools/ota_stubs"),
        "-I" + str(root / "main"),
        "-I" + str(root / "main/ui"),
        "-I" + str(root / "main/boot"),
        "-I" + str(root / "main/diagnostics"),
        "-I" + str(root / "main/display"),
        "-I" + str(root / "main/lock"),
        "-I" + str(root / "main/ota"),
        "-I" + str(root / "main/services"),
        "-I" + str(root / "main/settings"),
        "-I" + str(root / "main/time"),
        str(source),
        str(root / "main/ota/ota_history.c"),
        "-o", str(binary),
    ]
    subprocess.run(cmd, check=True)
    subprocess.run([str(binary)], check=True)
