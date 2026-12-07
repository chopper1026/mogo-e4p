"""阅读背景设置页目录、分页缓存、内置方格/点阵交互与可选原生 4bpp 渲染测试。
Exercise reading-background settings catalogue, 3-slot paged thumbnails, built-in Grid/Dots
selection, full-screen preview, offline fallback, layout bounds and optional native 4bpp raster PNGs.
SPDX-License-Identifier: Apache-2.0
"""
import argparse
from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import sd_path_test_source

ROOT = Path(__file__).resolve().parents[1]
RBG_C = ROOT / "main/ui/ui_reader_bg_settings.c"
BG_C = ROOT / "main/ui/ui_reader_background.c"


def strip_includes(text):
    out = []
    for line in text.splitlines():
        if line.lstrip().startswith("#include"):
            continue
        out.append(line)
    return "\n".join(out) + "\n"


def run_logic_tests():
    rbg_src = strip_includes(RBG_C.read_text(encoding="utf-8"))
    # Redirect /sdcard/pictures/... to test temp folders "pictures/...".
    rbg_src = rbg_src.replace('"/sdcard/pictures/backgrounds"', '"pictures/backgrounds"')
    rbg_src = rbg_src.replace('"/sdcard/pictures/wallpapers"', '"pictures/wallpapers"')
    rbg_src = rbg_src.replace('"/sdcard/pictures/covers"', '"pictures/covers"')
    rbg_src = rbg_src.replace('"/sdcard/pictures"', '"pictures"')
    unit = r'''
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

typedef struct { int x, y, width, height; } EpdRect;
enum EpdFontFlags { EPD_DRAW_ALIGN_LEFT = 0, EPD_DRAW_ALIGN_RIGHT = 1, EPD_DRAW_ALIGN_CENTER = 2 };
typedef enum { APP_REDRAW_NONE, APP_REDRAW_AREA, APP_REDRAW_PAGE, APP_REDRAW_FULL } app_redraw_t;
typedef enum { APP_HORIZONTAL_DEFAULT, APP_HORIZONTAL_LOCAL, APP_HORIZONTAL_TABS, APP_HORIZONTAL_BLOCK } app_horizontal_zone_t;
typedef enum {
    UI_GESTURE_NONE, UI_GESTURE_TAP, UI_GESTURE_LONG_PRESS,
    UI_GESTURE_SWIPE_L, UI_GESTURE_SWIPE_R, UI_GESTURE_SWIPE_U, UI_GESTURE_SWIPE_D,
} ui_gesture_type_t;
typedef struct { ui_gesture_type_t type; int x0, y0, x, y, hold_ms; } ui_gesture_event_t;

#define UI_LOCK_WIDTH 684
#define UI_LOCK_HEIGHT 1216
#define UI_NAV_TOP 1112
#define UI_NAV_TOUCH_TOP (UI_NAV_TOP - 16)
#define UI_GRAY_WHITE 0xFF
#define UI_GRAY_BLACK 0x00
#define UI_ICON_CHECK 1
#define UI_ICON_CHEVRON_LEFT 2
#define UI_ICON_CHEVRON_RIGHT 3
#define BOOK_IMAGE_FILE_MAX (50u * 1024u * 1024u)
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define APP_BOOK_BACKGROUND_BUILTIN_GRID "builtin:grid"
#define APP_BOOK_BACKGROUND_BUILTIN_DOTS "builtin:dots"
#define UI_READER_BG_BUILTIN_GRID APP_BOOK_BACKGROUND_BUILTIN_GRID
#define UI_READER_BG_BUILTIN_DOTS APP_BOOK_BACKGROUND_BUILTIN_DOTS
#define UI_READER_BG_SHEET_TOP 560
typedef enum { UI_READER_BG_PATTERN_NONE = 0, UI_READER_BG_PATTERN_GRID = 1, UI_READER_BG_PATTERN_DOTS = 2 } ui_reader_bg_pattern_t;

static int decoded, prepared, released;
static bool fail_alloc, fail_prepare, fail_save;
static bool sd_mounted = true;
static const char *unreadable_dir;
static bool board_sd_is_mounted(void) { return sd_mounted; }
static DIR *test_opendir(const char *path) {
    if (unreadable_dir && !strcmp(path, unreadable_dir)) { errno = EIO; return NULL; }
    return opendir(path);
}
#define opendir test_opendir
static char active_bg[288];

#ifndef ui_tr
static const char *ui_tr(const char *s) { return s ? s : ""; }
#endif
const char *ui_reader_bg_settings_summary(char *buf, size_t cap);
bool ui_reader_bg_settings_back(void);
static int ui_text_effective_px(int px) { return px; }
static int ui_text_fixed_width_px(int px, const char *s) {
    int w = 0;
    for (const unsigned char *p = (const unsigned char *)s; p && *p; ++p)
        if ((*p & 0xC0u) != 0x80u) w += *p < 128 ? px / 2 : px;
    return w;
}
static void ui_text_fixed_vc(uint8_t *fb, int x, int y, int px, const char *s, enum EpdFontFlags a, bool inv) {
    (void)fb; (void)x; (void)y; (void)px; (void)s; (void)a; (void)inv;
}
static void ui_fill_rect_fast(EpdRect r, uint8_t c, uint8_t *fb) { (void)r; (void)c; (void)fb; }
static void ui_fill_round_rect_raw(uint8_t *fb, EpdRect r, int rad, uint8_t c) { (void)fb; (void)r; (void)rad; (void)c; }
static void ui_draw_round_rect_raw(uint8_t *fb, EpdRect r, int rad, uint8_t c) { (void)fb; (void)r; (void)rad; (void)c; }
static void epd_fill_circle(int x, int y, int r, uint8_t c, uint8_t *fb) { (void)x; (void)y; (void)r; (void)c; (void)fb; }
static void epd_draw_pixel(int x, int y, uint8_t c, uint8_t *fb) { (void)x; (void)y; (void)c; (void)fb; }
static void ui_draw_icon(uint8_t *fb, int x, int y, int px, int id, uint8_t c) { (void)fb; (void)x; (void)y; (void)px; (void)id; (void)c; }
static void ui_nav_back(uint8_t *fb, int x, int y) { (void)fb; (void)x; (void)y; }
static void ui_nav_draw(uint8_t *fb, int tab) { (void)fb; (void)tab; }
static EpdRect ui_inset_rect(EpdRect r, int d) { return (EpdRect){r.x + d, r.y + d, r.width - 2 * d, r.height - 2 * d}; }
static bool ui_rect_hit(EpdRect r, int x, int y) { return x >= r.x && y >= r.y && x < r.x + r.width && y < r.y + r.height; }
static uint8_t ui_image_dither_gray(uint8_t g, int x, int y) { (void)x; (void)y; return g & 0xF0; }
static void *heap_caps_realloc(void *p, size_t size, int caps) { assert(caps == 3); return fail_alloc ? NULL : realloc(p, size); }
static bool book_image_file_grayscale(const char *p, bool png, int w, int h, uint8_t *gray) {
    assert(w == 80 && h == 142 && !png && strstr(p, ".jpg"));
    memset(gray, (uint8_t)(++decoded), (size_t)w * (size_t)h);
    return true;
}
static bool app_settings_book_background_is_builtin(const char *p) {
    return p && (!strcmp(p, APP_BOOK_BACKGROUND_BUILTIN_GRID) || !strcmp(p, APP_BOOK_BACKGROUND_BUILTIN_DOTS));
}
static const char *app_settings_book_background_path(void) { return active_bg; }
static bool app_settings_set_book_background_path(const char *p) {
    if (fail_save) return false;
    snprintf(active_bg, sizeof(active_bg), "%s", p ? p : "");
    return true;
}
static ui_reader_bg_pattern_t ui_reader_background_pattern(const char *p) {
    if (!p) return UI_READER_BG_PATTERN_NONE;
    if (!strcmp(p, UI_READER_BG_BUILTIN_GRID)) return UI_READER_BG_PATTERN_GRID;
    if (!strcmp(p, UI_READER_BG_BUILTIN_DOTS)) return UI_READER_BG_PATTERN_DOTS;
    return UI_READER_BG_PATTERN_NONE;
}
static uint8_t ui_reader_background_pattern_pixel(ui_reader_bg_pattern_t pat, int x, int y, int w, int h) {
    (void)pat; (void)x; (void)y; (void)w; (void)h; return 255;
}
static bool ui_reader_background_prepare(const char *p) { (void)p; ++prepared; return !fail_prepare; }
static void ui_reader_background_release(void) { ++released; }
static void ui_reader_background_paint_preview(uint8_t *fb, EpdRect r, bool b) { (void)fb; (void)r; (void)b; }
''' + sd_path_test_source() + rbg_src + r'''
static ui_gesture_event_t tap_at(EpdRect r) {
    return (ui_gesture_event_t){UI_GESTURE_TAP, r.x + r.width / 2, r.y + r.height / 2, r.x + r.width / 2, r.y + r.height / 2, 0};
}
static ui_gesture_event_t hold_at(EpdRect r) {
    return (ui_gesture_event_t){UI_GESTURE_LONG_PRESS, r.x + r.width / 2, r.y + r.height / 2, r.x + r.width / 2, r.y + r.height / 2, 600};
}

int main(void) {
    // 1. 默认打开 pictures/backgrounds（73 张图片），动态扫描、排序与 3 张一页的空闲批次解码。
    ui_reader_bg_settings_open();
    assert(!s_show_all && s_count == 73 && s_capacity >= 73 && !s_offline && !rbg_thumb_at(0));
    assert(!strcmp(s_items[0].name, "00.jpg") && !strcmp(s_items[72].name, "72.jpg"));
    // 一键切换到「全部图片」包含旧 pictures 散图（共 75 张），再切回背景目录恢复 73 张。
    ui_gesture_event_t scope_ev = tap_at(rbg_scope_rect());
    assert(ui_reader_bg_settings_gesture(&scope_ev) == APP_REDRAW_PAGE && s_show_all && s_count == 76);
    assert(ui_reader_bg_settings_gesture(&scope_ev) == APP_REDRAW_PAGE && !s_show_all && s_count == 73);
    assert(ui_reader_bg_settings_tick(true) == APP_REDRAW_NONE && decoded == 0);
    for (int i = 0; i < 3; ++i) {
        app_redraw_t r = ui_reader_bg_settings_tick(false);
        assert(r == (i == 2 ? APP_REDRAW_PAGE : APP_REDRAW_NONE));
        assert(decoded == i + 1);
    }
    assert(rbg_thumb_at(0)[0] == 1 && ui_reader_bg_settings_tick(false) == APP_REDRAW_NONE);

    // 2. 点选内置背景（纯白 -> 方格 -> 点阵）即时落盘并更新摘要。
    char summary[64];
    assert(!strcmp(ui_reader_bg_settings_summary(summary, sizeof(summary)), "纯白"));
    ui_gesture_event_t ev = tap_at(rbg_builtin_card_rect(1));
    assert(ui_reader_bg_settings_gesture(&ev) == APP_REDRAW_PAGE);
    assert(!strcmp(active_bg, APP_BOOK_BACKGROUND_BUILTIN_GRID));
    assert(!strcmp(ui_reader_bg_settings_summary(summary, sizeof(summary)), "方格"));
    ev = tap_at(rbg_builtin_card_rect(2));
    assert(ui_reader_bg_settings_gesture(&ev) == APP_REDRAW_PAGE);
    assert(!strcmp(active_bg, APP_BOOK_BACKGROUND_BUILTIN_DOTS));
    assert(!strcmp(ui_reader_bg_settings_summary(summary, sizeof(summary)), "点阵"));

    // 3. 翻页按钮与左右滑动翻页，以及尾页 1 张就绪即刷新。
    ev = tap_at(rbg_pager_next_rect());
    assert(ui_reader_bg_settings_gesture(&ev) == APP_REDRAW_AREA && s_page == 1);
    assert(ui_reader_bg_settings_take_scroll_pending() && !ui_reader_bg_settings_take_scroll_pending());
    assert(!rbg_thumb_at(0));
    assert(ui_reader_bg_settings_tick(false) == APP_REDRAW_NONE && rbg_thumb_at(0)[0] == 4);
    s_page = 24; // 73 = 24*3 + 1 -> 尾页仅 1 张
    assert(ui_reader_bg_settings_tick(false) == APP_REDRAW_PAGE && decoded == 5 && !rbg_thumb_at(1));
    s_page = 0;

    // 4. 点选自定义图片：先验证解码成功再落盘；解码失败保留原背景（点阵）。
    fail_prepare = true;
    ev = tap_at(rbg_gallery_card_rect(0));
    assert(ui_reader_bg_settings_gesture(&ev) == APP_REDRAW_PAGE && s_apply_index == 0);
    assert(ui_reader_bg_settings_tick(false) == APP_REDRAW_PAGE);
    assert(!strcmp(active_bg, APP_BOOK_BACKGROUND_BUILTIN_DOTS));
    fail_prepare = false;
    ev = tap_at(rbg_gallery_card_rect(1));
    assert(ui_reader_bg_settings_gesture(&ev) == APP_REDRAW_PAGE && s_apply_index == 1);
    assert(ui_reader_bg_settings_tick(false) == APP_REDRAW_PAGE);
    assert(!strcmp(active_bg, "pictures/backgrounds/01.jpg"));
    assert(!strcmp(ui_reader_bg_settings_summary(summary, sizeof(summary)), "01.jpg"));

    // 5. 长按进入全屏预览、左右滑切换、一键设为背景与返回列表。
    ev = hold_at(rbg_builtin_card_rect(1));
    assert(ui_reader_bg_settings_gesture(&ev) == APP_REDRAW_PAGE && s_preview_open && s_preview_index == 1 && s_preview_ready);
    assert(ui_reader_bg_settings_zone(300, 400) == APP_HORIZONTAL_LOCAL);
    ev = tap_at(rbg_preview_apply_btn());
    assert(ui_reader_bg_settings_gesture(&ev) == APP_REDRAW_PAGE && !strcmp(active_bg, APP_BOOK_BACKGROUND_BUILTIN_GRID));
    ui_gesture_event_t swipe_l = {UI_GESTURE_SWIPE_L, 500, 500, 200, 500, 0};
    assert(ui_reader_bg_settings_gesture(&swipe_l) == APP_REDRAW_PAGE && s_preview_index == 2);
    assert(ui_reader_bg_settings_gesture(&swipe_l) == APP_REDRAW_PAGE && s_preview_index == 3 && s_preview_pending);
    assert(ui_reader_bg_settings_tick(false) == APP_REDRAW_PAGE && s_preview_ready);
    assert(ui_reader_bg_settings_back() && !s_preview_open);
    assert(!ui_reader_bg_settings_back());

    // 6. 失卡降级：释放图片缓存但保留内置背景可选，自定义预览自动退回。
    ev = hold_at(rbg_gallery_card_rect(0));
    assert(ui_reader_bg_settings_gesture(&ev) == APP_REDRAW_PAGE && s_preview_open && s_preview_index == 3);
    ui_reader_bg_settings_media_lost();
    assert(s_offline && s_count == 0 && !s_preview_open);
    ev = tap_at(rbg_builtin_card_rect(0));
    assert(ui_reader_bg_settings_gesture(&ev) == APP_REDRAW_PAGE && !active_bg[0]);

    // 7. 几何与边界不变量：全部卡片不重叠且严格在 UI_NAV_TOP (1112) 之上。
    EpdRect hero = rbg_hero_rect();
    EpdRect b0 = rbg_builtin_card_rect(0), b2 = rbg_builtin_card_rect(2);
    EpdRect g0 = rbg_gallery_card_rect(0), g2 = rbg_gallery_card_rect(2);
    assert(hero.y > RBG_HEADER_BOTTOM && hero.y + hero.height < RBG_BUILTIN_SEC_Y);
    assert(b0.y + b0.height < RBG_CUSTOM_SEC_Y && b2.x + b2.width <= 648);
    assert(g0.y + g0.height < UI_NAV_TOP && g2.x + g2.width <= 648);
    EpdRect pbtn = rbg_preview_apply_btn();
    assert(rbg_preview_frame_rect().y + rbg_preview_frame_rect().height < pbtn.y && pbtn.y + pbtn.height < UI_NAV_TOP);

    // 8. OOM 安全退出。
    ui_reader_bg_settings_close();
    fail_alloc = true;
    ui_reader_bg_settings_open();
    assert(!s_offline && s_count == 0 && !strcmp(s_notice, "图片列表未完整读取"));
    ui_reader_bg_settings_close();
    fail_alloc = false;

    // 单目录错误不隐藏范围切换；失卡才停用卡内图片。
    // A directory failure leaves the scope switch reachable; only unmount disables card images.
    unreadable_dir = "pictures/backgrounds";
    ui_reader_bg_settings_open();
    assert(!s_offline && s_count == 0 && !strcmp(s_notice, "图片列表未完整读取"));
    ev = tap_at(rbg_scope_rect());
    assert(ui_reader_bg_settings_gesture(&ev) == APP_REDRAW_PAGE && s_show_all);
    assert(!s_offline && s_count == 3 && !strcmp(s_notice, "图片列表未完整读取"));
    ui_reader_bg_settings_close();
    unreadable_dir = NULL;
    sd_mounted = false;
    ui_reader_bg_settings_open();
    assert(s_offline && !s_count);
    ui_reader_bg_settings_close();
    sd_mounted = true;

    // 9. 阅读内半屏背景抽屉：内置即时切换、目录一键切换、自定义图验证与回滚、分页、横滑归属、关闭不释放正文缓存、几何边界。
    ui_reader_bg_sheet_open();
    assert(!s_show_all && s_count == 73 && !s_offline && s_page == 0);
    bool bg_changed = false;
    unreadable_dir = "pictures/wallpapers";
    ev = tap_at(rbg_sheet_scope_rect());
    assert(ui_reader_bg_sheet_gesture(&ev, &bg_changed) == APP_REDRAW_PAGE && !bg_changed && s_show_all);
    assert(!s_offline && s_count == 75 && !strcmp(s_notice, "图片列表未完整读取"));
    unreadable_dir = NULL;
    assert(ui_reader_bg_sheet_gesture(&ev, &bg_changed) == APP_REDRAW_PAGE && !s_show_all);
    ev = tap_at(rbg_sheet_scope_rect());
    assert(ui_reader_bg_sheet_gesture(&ev, &bg_changed) == APP_REDRAW_PAGE && !bg_changed && s_show_all && s_count == 76);
    assert(ui_reader_bg_sheet_gesture(&ev, &bg_changed) == APP_REDRAW_PAGE && !bg_changed && !s_show_all && s_count == 73);
    int decoded_before = decoded;
    for (int i = 0; i < 3; ++i) {
        app_redraw_t r = ui_reader_bg_sheet_tick(false, &bg_changed);
        assert(!bg_changed && r == (i == 2 ? APP_REDRAW_PAGE : APP_REDRAW_NONE));
    }
    assert(decoded == decoded_before + 3);
    ev = tap_at(rbg_sheet_builtin_rect(1));
    assert(ui_reader_bg_sheet_gesture(&ev, &bg_changed) == APP_REDRAW_PAGE && bg_changed);
    assert(!strcmp(active_bg, APP_BOOK_BACKGROUND_BUILTIN_GRID));
    ev = tap_at(rbg_sheet_builtin_rect(2));
    assert(ui_reader_bg_sheet_gesture(&ev, &bg_changed) == APP_REDRAW_PAGE && bg_changed);
    assert(!strcmp(active_bg, APP_BOOK_BACKGROUND_BUILTIN_DOTS));
    ev = tap_at(rbg_sheet_next_rect());
    assert(ui_reader_bg_sheet_gesture(&ev, &bg_changed) == APP_REDRAW_PAGE && !bg_changed && s_page == 1);
    ui_gesture_event_t sheet_swipe_r = {UI_GESTURE_SWIPE_R, 200, RBG_SHEET_GALLERY_Y + 40, 500, RBG_SHEET_GALLERY_Y + 40, 0};
    assert(ui_reader_bg_sheet_gesture(&sheet_swipe_r, &bg_changed) == APP_REDRAW_PAGE && !bg_changed && s_page == 0);
    assert(ui_reader_bg_sheet_zone(300, RBG_SHEET_GALLERY_Y + 20) == APP_HORIZONTAL_LOCAL);
    assert(ui_reader_bg_sheet_zone(300, RBG_SHEET_BUILTIN_Y + 20) == APP_HORIZONTAL_BLOCK);
    fail_prepare = true;
    ev = tap_at(rbg_sheet_gallery_rect(0));
    assert(ui_reader_bg_sheet_gesture(&ev, &bg_changed) == APP_REDRAW_PAGE && !bg_changed && s_apply_index == 0);
    assert(ui_reader_bg_sheet_tick(false, &bg_changed) == APP_REDRAW_PAGE && !bg_changed);
    assert(!strcmp(active_bg, APP_BOOK_BACKGROUND_BUILTIN_DOTS));
    fail_prepare = false;
    ev = tap_at(rbg_sheet_gallery_rect(1));
    assert(ui_reader_bg_sheet_gesture(&ev, &bg_changed) == APP_REDRAW_PAGE && !bg_changed && s_apply_index == 1);
    assert(ui_reader_bg_sheet_tick(false, &bg_changed) == APP_REDRAW_PAGE && bg_changed);
    assert(!strcmp(active_bg, "pictures/backgrounds/01.jpg"));
    int released_before = released;
    ui_reader_bg_sheet_close();
    assert(released == released_before && s_count == 0 && !rbg_thumb_at(0));
    EpdRect sb0 = rbg_sheet_builtin_rect(0), sb2 = rbg_sheet_builtin_rect(2);
    EpdRect sg0 = rbg_sheet_gallery_rect(0), sg2 = rbg_sheet_gallery_rect(2);
    assert(sb0.y > UI_READER_BG_SHEET_TOP + 80 && sb0.y + sb0.height < RBG_SHEET_CUSTOM_Y && sb2.x + sb2.width <= 648);
    assert(sg0.y > RBG_SHEET_NOTICE_Y + 26 && sg0.y + sg0.height < UI_LOCK_HEIGHT && sg2.x + sg2.width <= 648);

    puts("PASS: reading_bg_gallery (73 sorted images, 3-slot batched decode, built-in white/grid/dots, tap-to-apply + fault rollback, full-screen preview carousel, offline fallback, in-reader half-sheet, bounds and OOM)");
    return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix="mogo-rbg-logic-") as tmp:
        folder = Path(tmp)
        pictures = folder / "pictures"
        pictures.mkdir()
        bgs = pictures / "backgrounds"
        bgs.mkdir()
        for i in range(73):
            (bgs / f"{i:02d}.jpg").write_bytes(b"picture")
        (bgs / "._hidden.jpg").touch()
        (bgs / "empty.jpg").touch()
        (pictures / "wallpapers").mkdir()
        (pictures / "wallpapers" / "wall.jpeg").write_bytes(b"picture")
        (pictures / "legacy_a.jpg").write_bytes(b"picture")
        (pictures / "legacy_b.jpg").write_bytes(b"picture")
        src, binary = folder / "test.c", folder / "test"
        src.write_text(unit, encoding="utf-8")
        subprocess.run(
            ["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
             "-fsanitize=address,undefined", str(src), "-o", str(binary)],
            check=True,
        )
        subprocess.run([str(binary)], cwd=folder, check=True)


def run_raster_preview(output_dir: Path):
    import file_ui_host_test as native
    from reader_title_style_preview import function

    output_dir.mkdir(parents=True, exist_ok=True)
    rbg_src = strip_includes(RBG_C.read_text(encoding="utf-8"))
    code = native.unit().split("typedef struct {char path[288];", 1)[0]
    code += r'''
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#define BOOK_IMAGE_FILE_MAX (50u * 1024u * 1024u)
#define APP_BOOK_BACKGROUND_BUILTIN_GRID "builtin:grid"
#define APP_BOOK_BACKGROUND_BUILTIN_DOTS "builtin:dots"
#define UI_READER_BG_BUILTIN_GRID APP_BOOK_BACKGROUND_BUILTIN_GRID
#define UI_READER_BG_BUILTIN_DOTS APP_BOOK_BACKGROUND_BUILTIN_DOTS
#define UI_READER_BG_SHEET_TOP 560
typedef enum { UI_READER_BG_PATTERN_NONE = 0, UI_READER_BG_PATTERN_GRID = 1, UI_READER_BG_PATTERN_DOTS = 2 } ui_reader_bg_pattern_t;
const char *ui_reader_bg_settings_summary(char *buf, size_t cap);
bool ui_reader_bg_settings_back(void);
static char active_bg[288];
static bool board_sd_is_mounted(void) { return true; }
static bool app_settings_book_background_is_builtin(const char *p) {
    return p && (!strcmp(p, APP_BOOK_BACKGROUND_BUILTIN_GRID) || !strcmp(p, APP_BOOK_BACKGROUND_BUILTIN_DOTS));
}
static const char *app_settings_book_background_path(void) { return active_bg; }
static bool app_settings_set_book_background_path(const char *p) {
    snprintf(active_bg, sizeof(active_bg), "%s", p ? p : "");
    return true;
}
static bool book_image_file_grayscale(const char *p, bool png, int w, int h, uint8_t *gray) {
    (void)png;
    int seed = strstr(p, "paper") ? 0 : strstr(p, "linen") ? 1 : 2;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (seed == 0) gray[y * w + x] = (uint8_t)(215 + ((x + y) % 24));
            else if (seed == 1) gray[y * w + x] = (uint8_t)(((x % 6 == 0) || (y % 8 == 0)) ? 175 : 235);
            else gray[y * w + x] = (uint8_t)(180 + (y * 60 / h));
        }
    }
    return true;
}
static bool ui_reader_background_prepare(const char *p) { (void)p; return true; }
static void ui_reader_background_release(void) {}
static void ui_reader_background_paint_preview(uint8_t *fb, EpdRect area, bool blend) {
    for (int y = 0; y < area.height; ++y) {
        for (int x = 0; x < area.width; ++x) {
            uint8_t bg = (uint8_t)(200 + ((x / 8 + y / 8) % 2) * 32);
            if (!blend) epd_draw_pixel(area.x + x, area.y + y, bg, fb);
            else if (pixel_at(fb, area.x + x, area.y + y) >= 0xd0) epd_draw_pixel(area.x + x, area.y + y, bg, fb);
        }
    }
}
'''
    code += function("ui_image_dither_gray", ROOT / "main/ui/ui_image_dither.c") + "\n"
    code += function("ui_reader_background_pattern", BG_C) + "\n"
    code += function("ui_reader_background_pattern_pixel", BG_C) + "\n"
    code += sd_path_test_source()
    code += (rbg_src
             .replace('"/sdcard/pictures/backgrounds"', 'g_backgrounds_dir')
             .replace('"/sdcard/pictures/wallpapers"', 'g_wallpapers_dir')
             .replace('"/sdcard/pictures/covers"', 'g_covers_dir')
             .replace('"/sdcard/pictures"', 'g_pictures_dir'))
    code = ("static char g_pictures_dir[512], g_backgrounds_dir[544], g_wallpapers_dir[544], g_covers_dir[544];\n" + code)
    code += r'''
static void dump_view(uint8_t *fb, const char *dir, const char *name) {
    char path[1024];
    ui_clear_page(fb);
    ui_nav_status(fb);
    ui_reader_bg_settings_render(fb);
    snprintf(path, sizeof(path), "%s/%s.raw", dir, name);
    save(path, fb);
}

static void dump_sheet_view(uint8_t *fb, const char *dir, const char *name, ui_reader_bg_pattern_t pat) {
    char path[1024];
    ui_clear_page(fb);
    // 上半屏模拟真实阅读正文 + 当前生效背景，不含页眉底部灰色细横线。
    if (pat != UI_READER_BG_PATTERN_NONE) {
        for (int y = 0; y < UI_READER_BG_SHEET_TOP; ++y) {
            for (int x = 0; x < UI_LOCK_WIDTH; ++x) {
                uint8_t bg = ui_reader_background_pattern_pixel(pat, x, y, UI_LOCK_WIDTH, UI_LOCK_HEIGHT);
                if (bg < 0xF0) epd_draw_pixel(x, y, bg, fb);
            }
        }
    }
    ui_text_fixed_vc(fb, 36, 44, 22, "第十四章 山中笔记", EPD_DRAW_ALIGN_LEFT, false);
    ui_text_fixed_vc(fb, 648, 44, 22, "10:26  94%", EPD_DRAW_ALIGN_RIGHT, false);
    const char *lines[] = {
        "　　清晨的山雾沿着石阶缓缓散开，竹林里传来细碎的风",
        "声。翻开手边的纸页，淡灰格线衬着墨色字迹，读起来像",
        "摊开一本随身携带的手帐。",
        "　　合上窗棂之前，远处的钟声刚刚落定。把喜欢的纸纹",
        "直接留在书页里，不必退出阅读也能随时切换方格、点阵",
        "或自定义图片底纹。",
    };
    for (int i = 0; i < 6; ++i) {
        ui_text_fixed_vc(fb, 42, 118 + i * 68, 34, lines[i], EPD_DRAW_ALIGN_LEFT, false);
    }
    // 底部半屏抽屉外壳与返回图标（与 app_book.c draw_sheet + draw_sheet_back 对齐）。
    ui_fill_rect_fast((EpdRect){0, UI_READER_BG_SHEET_TOP + 28, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - UI_READER_BG_SHEET_TOP - 28}, UI_GRAY_WHITE, fb);
    ui_fill_round_rect_raw(fb, (EpdRect){0, UI_READER_BG_SHEET_TOP, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - UI_READER_BG_SHEET_TOP + 28}, 28, UI_GRAY_WHITE);
    ui_draw_round_rect_raw(fb, (EpdRect){0, UI_READER_BG_SHEET_TOP, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - UI_READER_BG_SHEET_TOP + 28}, 28, 0x30);
    ui_text_fixed_vc(fb, 342, UI_READER_BG_SHEET_TOP + 58, 28, "阅读背景", EPD_DRAW_ALIGN_CENTER, false);
    epd_fill_circle(64, UI_READER_BG_SHEET_TOP + 58, 24, 0xe0, fb);
    ui_draw_icon(fb, 64, UI_READER_BG_SHEET_TOP + 58, 30, UI_ICON_CHEVRON_LEFT, UI_GRAY_BLACK);
    ui_reader_bg_sheet_render(fb);
    snprintf(path, sizeof(path), "%s/%s.raw", dir, name);
    save(path, fb);
}

int main(int argc, char **argv) {
    assert(argc == 2 && ttf_font_open_builtin() == ESP_OK);
    snprintf(g_pictures_dir, sizeof(g_pictures_dir), "%s/pictures", argv[1]);
    snprintf(g_backgrounds_dir, sizeof(g_backgrounds_dir), "%s/pictures/backgrounds", argv[1]);
    snprintf(g_wallpapers_dir, sizeof(g_wallpapers_dir), "%s/pictures/wallpapers", argv[1]);
    snprintf(g_covers_dir, sizeof(g_covers_dir), "%s/pictures/covers", argv[1]);
    mkdir(g_pictures_dir, 0775);
    mkdir(g_backgrounds_dir, 0775);
    const char *files[4] = {"paper.png", "linen.jpg", "kraft.jpg", "ink-wash.png"};
    for (int i = 0; i < 4; ++i) {
        char fp[600];
        snprintf(fp, sizeof(fp), "%s/%s", g_backgrounds_dir, files[i]);
        FILE *f = fopen(fp, "wb"); assert(f); fputs("img", f); fclose(f);
    }
    uint8_t *fb = malloc(684 * 1216 / 2);
    assert(fb);

    // 100% 字号：方格选中 + 3 张缩略图加载完成
    font_percent = 100;
    app_settings_set_book_background_path(APP_BOOK_BACKGROUND_BUILTIN_GRID);
    ui_reader_bg_settings_open();
    for (int i = 0; i < 4; ++i) ui_reader_bg_settings_tick(false);
    dump_view(fb, argv[1], "rbg_main_grid");

    // 点阵选中
    ui_gesture_event_t ev = {UI_GESTURE_TAP, 550, 520, 550, 520, 0};
    ui_reader_bg_settings_gesture(&ev);
    dump_view(fb, argv[1], "rbg_main_dots");

    // 200% 大字号极限压测
    font_percent = 200;
    dump_view(fb, argv[1], "rbg_main_200pct");

    // 全屏预览：方格
    font_percent = 100;
    rbg_open_preview(1);
    dump_view(fb, argv[1], "rbg_preview_grid");

    // 全屏预览：点阵
    rbg_open_preview(2);
    dump_view(fb, argv[1], "rbg_preview_dots");

    // 无卡离线状态
    ui_reader_bg_settings_back();
    ui_reader_bg_settings_media_lost();
    dump_view(fb, argv[1], "rbg_main_offline");

    ui_reader_bg_settings_close();

    // 阅读内半屏抽屉（上方真实书页 + 下方半屏背景抽屉）
    app_settings_set_book_background_path(APP_BOOK_BACKGROUND_BUILTIN_GRID);
    ui_reader_bg_sheet_open();
    bool changed = false;
    for (int i = 0; i < 4; ++i) ui_reader_bg_sheet_tick(false, &changed);
    dump_sheet_view(fb, argv[1], "rbg_sheet_grid", UI_READER_BG_PATTERN_GRID);
    app_settings_set_book_background_path(APP_BOOK_BACKGROUND_BUILTIN_DOTS);
    dump_sheet_view(fb, argv[1], "rbg_sheet_dots", UI_READER_BG_PATTERN_DOTS);
    ui_reader_bg_sheet_close();

    free(fb);
    ttf_font_unload();
    puts("PASS: native 4bpp raster rendering for reading background settings & in-reader half-sheet (100% & 200%, grid/dots/offline/previews/sheet)");
    return 0;
}
'''
    native.run(output_dir.resolve(), code)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--render-out", type=Path, help="Optional directory to render native 4bpp PNG previews")
    args = parser.parse_args()
    run_logic_tests()
    if args.render_out:
        run_raster_preview(args.render_out)
