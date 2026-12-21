/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 用户修订：快刷只保留 1 位封面，转码后立即释放灰阶；切换模式或对比度清理旧格式。
 * User revision: fast Home retains only a 1-bit cover, releases gray after conversion, and drops stale formats on mode/contrast changes.
 * 用户修订：首页原比例点阵独立落卡，复用灰阶缩略图；普通/水波纹复用灰阶缓存，始终预留内存。
 * User revision: persist proportional Home monochrome separately and reuse gray thumbnail files; ordinary/water reuse gray caches with a memory reserve.
 * 中文：首页使用真实续读与完整缓存书摘；绘图不读卡。
 * English: Home uses real resume data and cached complete sentences; painting never reads media.
 * 冻结（用户2026-11-28修订）：为露出题头背景，连续阅读可独立隐藏，默认显示天数、七本紧贴递增书脊与状态；不移动头像或组件，不影响有效阅读统计。每日满30分钟达标，保留跨月摘要，不恢复旧月明细或旧目标组件。
 * Frozen (user revision 2026-11-28): allow hiding the streak to reveal header art. Default to days, seven ascending spines and status. Preserve the avatar, slots, tracking, thirty-minute goal and cross-month summary; do not restore old monthly details or goal widgets.
 * 冻结（用户2026-12-20/2026-12-21修订）：首页升级为 2 列 × 4 行多尺寸 Bento 自由网格（支持 1×1 / 2×1 / 1×2 / 2×2；卡片边框样式可在外观页切换，默认细灰圆角 R=20 + 1px 0x90，可选纸雕浮影 R=10 + 2px 实线墨框 + 6px 渐淡纸影，2026-12-21 新增无边框纯白圆角无描边无阴影选项），
 * 现有 4 个组件（最近阅读、迷你书库、天气、阅读统计）均唯一且全量支持四种尺寸；长按首页原地进入 1:1 所见即所得编辑态并每步即时落盘，
 * 未占满格子保持纯净无框留白；天气 2×2/2×1/1×2 复用 684×472 底图裁剪进卡面、1×1 纯白极简；最近阅读三样式仅作用于 2×2。
 * Frozen (user revision 2026-12-20/2026-12-21): Home uses a 2x4 multi-size Bento grid (1x1/2x1/1x2/2x2; selectable card border style defaulting to Soft R=20 1px 0x90 with optional Paper Lift R=10 2px 0x20 + 6px feathered shadow and 2026-12-21 Borderless with no stroke/shadow) with unique widgets across all four sizes,
 * 1:1 WYSIWYG inline edit mode with instant save per edit, and clean frameless empty space; Weather crops 684x472 art for 2x2/2x1/1x2 and uses pure white for 1x1; Recent Reading's three styles apply to 2x2.
 * 冻结（用户2026-11-30修订）：为缩短首屏等待，真实书目先独立呈现，作者和封面随后补齐；仅迷你书库提前调度，扇页交互与其他组件保持不变。
 * Frozen (user revision 2026-11-30): for faster entry, show real deck entries before enriching authors and covers. Schedule only the mini library earlier; retain fan interactions and other widgets.
 * 用户2026-11-03修订：最近阅读移除设置图标及其点击入口，组件配置保留长按区域或设置页入口。
 * User revision 2026-11-03: remove the Reading settings icon and tap target; retain configuration through a region hold or Settings.
 * 用户修订：缓存原位换位，只用一个条目的栈空间；保留复用速度，避免启动时复制七条占用半个主任务栈。
 * User revision: reorder the cache in place with one stack entry, retaining hot reuse without copying seven entries into half the main stack at boot.
 * 用户最新修订：续读书名复用已加载系统字体，按原40px直接生成字形；不加载阅读字体或增加内建字库。
 * Latest user revision: resume titles reuse the loaded system face at the original 40px, without loading the reader face or adding built-in fonts.
 * 用户修订：首页静止时按分钟局部更新时间，不扫描图书或重画整页；保留快刷白底。
 * User revision: locally advance the idle clock by minute without scanning books or repainting the page; retain the fast white background.
 * 用户修订：界面底色与控件统一黑、白和固定灰，续读卡改白底；封面和头像保留原灰阶。
 * User revision: UI surfaces and controls use black, white and one fixed gray; resume cards are white, while covers and avatars retain their tones.
 * 用户2026-11-06修订：移除“首页”文字，打卡题头沿用左侧起点和批准的固定字号，不随系统字号缩放。
 * User revision 2026-11-06: remove the Home title; the streak keeps the left anchor and approved fixed sizes independent of system text scale.
 * 用户2026-11-10修订：最近阅读采用现代书刊排版，以错层纸页、大号进度和引文点缀白底。
 * User revision 2026-11-10: style recent reading as a modern book spread with offset pages, large progress and quotation accents on white.
 * 用户2026-12-14修订：最近阅读扩展为「书刊 / 画廊 / 叠层」三样式，仅在「首页组件」页面切换，首页画面保持纯净无额外切换按钮。
 * User revision 2026-12-14: expand recent reading to three switchable styles (Editorial / Gallery / Layered), configured exclusively in Home Components so Home stays clean.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "app.h"
#ifdef ESP_PLATFORM
#include "../diagnostics/reader_perf.h"
#endif
#include "app_content_open.h"
#include "boot_state.h"
#include "app_registry.h"
#include "app_components_mode.h"
#include "weather_service.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#endif
#ifndef EXT_RAM_BSS_ATTR
#define EXT_RAM_BSS_ATTR
#endif
#include "esp_timer.h"
#include "ui_weather.h"
#include "reading_journal.h"
#include "ui_reading_journal.h"
#include "ui_reading_streak.h"
#include "app_reading_journal_mode.h"
#include "book_cover.h"
#include "book_cover_jobs.h"
#include "ui_image_dither.h"
#include "book_metadata.h"
#include "book_progress.h"
#include "book_store.h"
#include "book_file_path.h"
#include "book_title.h"
#include "book_excerpt.h"
#include "ui_wallpaper.h"
#include "ui_avatar.h"
#include "ui_header_bg.h"
#include "ui_builtin_image.h"
#include "board_crashlog.h"
#include "display.h"
#include "display_refresh.h"
#include "board_sd.h"
#include "settings.h"
#include "home_components.h"
#include "home_library.h"
#include "home_library_jobs.h"
#include "ui_mini_library.h"
#include "ttf_font.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_home_grid.h"
#include "ui_home_card.h"
#include "ui_menu.h"
#include "../ui/ui_locale.h"
#include "ui_nav.h"

typedef struct {
    char path[BOOK_STORE_PATH_MAX];
    char title[128];
    char author[128];
    uint8_t *cover;
    bool cover_fast;
    uint16_t cover_width,cover_height;
    time_t modified;
    book_progress_t progress;
    bool has_progress;
} home_book_t;

// 首页书目、封面索引与头像是普通 UI 数据，不占用片内堆的预算。
// Home book entries, cover metadata and avatar are ordinary UI data; keep them out of internal RAM.
static EXT_RAM_BSS_ATTR home_book_t s_current, s_recent[6];
typedef struct {
    char path[BOOK_STORE_PATH_MAX];
    char title[128];
    char author[128];
    off_t size;
    time_t modified;
    uint8_t *pixels;
    bool fast;
    uint16_t width,height;
} home_cover_cache_t;
static EXT_RAM_BSS_ATTR home_cover_cache_t s_cover_cache[7];
#define HOME_COVER_RESERVE (512u * 1024u)
static int s_cover_next;
#define HOME_BACKGROUND_QUIET_MS 1500
#define HOME_MINI_QUIET_MS 180
static bool s_weather_tomorrow;
static int64_t s_background_after_ms;
static int64_t s_mini_after_ms;
static unsigned s_widget_dirty;
#define HOME_REGION_TOP UI_HOME_GRID_TOP
#define HOME_REGION_HEIGHT ((UI_NAV_TOP - HOME_REGION_TOP) / APP_HOME_SLOT_COUNT)
_Static_assert(HOME_REGION_TOP + APP_HOME_SLOT_COUNT * HOME_REGION_HEIGHT == UI_NAV_TOP, "Home regions meet navigation");
static EpdRect home_region(unsigned slot) { return (EpdRect){0,HOME_REGION_TOP+(int)slot*HOME_REGION_HEIGHT,684,HOME_REGION_HEIGHT}; }
static EpdRect home_item_rect(const app_home_grid_item_t *it) {
    return ui_home_grid_rect(it->col, it->row, it->w, it->h);
}
static bool s_edit_mode;
static bool s_edit_open_requested;
static int s_edit_selected = -1;
static bool s_edit_moving;
typedef enum {
    HOME_EDIT_SHEET_NONE = 0,
    HOME_EDIT_SHEET_ADD,
    HOME_EDIT_SHEET_PRESET,
} home_edit_sheet_t;
static home_edit_sheet_t s_edit_sheet;
static uint8_t s_edit_add_col, s_edit_add_row;
static bool s_scan_pending;
static bool s_books_cache_valid;
static bool s_cached_sd_present;
static bool s_cached_sd_mounted;
static unsigned s_cached_store_revision;
static char s_cached_books_dir[128];
static char s_cached_last_path[BOOK_STORE_PATH_MAX];
static EpdRect s_area;
static bool s_clock_pending;
static bool s_streak_pending;
static reading_streak_view_t s_streak;
static int64_t s_clock_minute=-2;
static char s_excerpt[BOOK_EXCERPT_CAP];
static EXT_RAM_BSS_ATTR uint8_t s_avatar[60*60];
static bool s_avatar_ready,s_avatar_pending;
static char s_avatar_path[288];
static EpdRect s_pressed;
static bool s_press_pending;

static EpdRect reading_cover_rect(unsigned slot) {
    const int top=home_region(slot).y;
    const uint8_t style=app_home_reading_style();
    if(style==APP_HOME_READING_STYLE_GALLERY)return (EpdRect){36,top+28,214,296};
    if(style==APP_HOME_READING_STYLE_LAYERED)return (EpdRect){456,top+20,178,244};
    return (EpdRect){36,top+84,178,242};
}
static bool continue_card_pressed(unsigned slot) { return s_press_pending && s_pressed.y == home_region(slot).y; }
static EpdRect reading_cover_rect_for(EpdRect card) {
    const ui_home_card_size_t sz = ui_home_card_size_for_rect(card);
    card = ui_home_card_face_rect(card);
    if (sz == UI_HOME_SIZE_1X1) return (EpdRect){card.x + 18, card.y + 38, 92, 132};
    if (sz == UI_HOME_SIZE_2X1) return (EpdRect){card.x + 22, card.y + 26, 114, 160};
    if (sz == UI_HOME_SIZE_1X2) return (EpdRect){card.x + (card.width - 152) / 2, card.y + 24, 152, 208};
    const uint8_t style = app_home_reading_style();
    if (style == APP_HOME_READING_STYLE_GALLERY) return (EpdRect){card.x + 24, card.y + 24, 198, 274};
    if (style == APP_HOME_READING_STYLE_LAYERED) return (EpdRect){card.x + card.width - 196, card.y + 20, 170, 234};
    return (EpdRect){card.x + 24, card.y + 78, 172, 232};
}
static EpdRect continue_card_hit_rect_for(EpdRect card) {
    return ui_inset_rect(card, 4);
}
static bool continue_card_pressed_rect(EpdRect card) {
    return s_press_pending && s_pressed.x == card.x && s_pressed.y == card.y &&
           s_pressed.width == card.width && s_pressed.height == card.height;
}
static EpdRect control_feedback_area(EpdRect control) {
    EpdRect cover = reading_cover_rect_for(control);
    return (EpdRect){cover.x - 4, cover.y - 4, cover.width + 8, cover.height + 8};
}
static bool s_home_force_full_once, s_manual_refresh_pending;
static char s_pending_open_path[BOOK_STORE_PATH_MAX];
static uint32_t s_cached_progress_revision=UINT32_MAX;
static home_book_t *book_at(int index);
enum { MINI_IDLE, MINI_SELECT, MINI_CLOSE, MINI_WAIT, MINI_OPEN, MINI_SETTLE };
static unsigned s_mini_motion, s_mini_step, s_mini_from;
static int64_t s_mini_due;
static ui_mini_library_frame_t mini_frame(void) {
    home_library_view_t v=home_library_view();
    ui_mini_library_frame_t f={v.selected,256,256,false};
    if(s_mini_motion==MINI_SELECT) {f.from=s_mini_from;f.progress=s_mini_step*256/3;f.motion=true;}
    if(s_mini_motion==MINI_CLOSE) {f.spread=256-s_mini_step*128;f.motion=true;}
    if(s_mini_motion==MINI_WAIT) {f.spread=0;f.motion=true;}
    if(s_mini_motion==MINI_OPEN) {f.spread=s_mini_step*128;f.motion=true;}
    return f;
}
static void mini_cancel(void) {s_mini_motion=MINI_IDLE;s_mini_step=0;}
static void home_cover_generation_begin(void);
static bool home_book_work_running(void);

static bool is_book(const char *name) {
    if (!name[0] || name[0] == '.' || !strncmp(name, "._", 2)) return false;
    return book_file_path_supported(name);
}
static void copy_title(char *dst, size_t cap, const char *src) {
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)src[n] & 0xc0) == 0x80) --n;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}

static void title_for(home_book_t *item) {
    if (!book_title_from_path(item->path, item->title, sizeof(item->title)))
        copy_title(item->title, sizeof(item->title), "未命名");
}

static void consider_book(const char *path, const struct stat *st) {
    if (book_file_path_is_highlight_export(path)) return;
    if (s_current.path[0] && !strcmp(path, s_current.path)) return;
    book_progress_t progress = {0};
    bool has_progress = st->st_size >= 0 && (uint64_t)st->st_size <= UINT32_MAX &&
                        book_progress_load(path, (uint32_t)st->st_size, &progress);
    for (int i=0;i<6;++i) if (!strcmp(path,s_recent[i].path)) return;
    uint64_t score = has_progress ? (UINT64_C(1) << 32) + progress.last_open_s : (uint64_t)st->st_mtime;
    int slot = -1;
    for (int i = 0; i < 6; ++i) {
        uint64_t other = s_recent[i].has_progress ?
            (UINT64_C(1) << 32) + s_recent[i].progress.last_open_s : (uint64_t)s_recent[i].modified;
        if (!s_recent[i].path[0] || score > other) { slot = i; break; }
    }
    if (slot < 0) return;
    for (int i = 5; i > slot; --i) s_recent[i] = s_recent[i - 1];
    memset(&s_recent[slot], 0, sizeof(s_recent[slot]));
    snprintf(s_recent[slot].path, sizeof(s_recent[slot].path), "%s", path);
    s_recent[slot].modified = st->st_mtime;
    s_recent[slot].has_progress = has_progress;
    if (has_progress) s_recent[slot].progress = progress;
}

static void scan_root(const char *root) {
    DIR *dir = opendir(root);
    if (!dir) return;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (!is_book(entry->d_name)) continue;
        char path[BOOK_STORE_PATH_MAX];
        if (snprintf(path, sizeof(path), "%s/%s", root, entry->d_name) >= sizeof(path)) continue;
        struct stat st;
        if (!stat(path, &st) && S_ISREG(st.st_mode)) consider_book(path, &st);
    }
    closedir(dir);
}

static bool recent_visit(const char *path,const book_progress_t *progress,void *ctx) {
    (void)ctx;
    struct stat st;
    if (is_book(path) && !stat(path,&st) && S_ISREG(st.st_mode) && st.st_size>=0 && (uint64_t)st.st_size==progress->file_size)
        consider_book(path,&st);
    return true;
}
static void scan_books(void) {
    char last[BOOK_STORE_PATH_MAX];
    // 不支持的恢复记录只跳过，不删除其他固件的缓存和阅读位置。
    // Ignore unsupported resume records without deleting another firmware's cache or progress.
    if (book_progress_last_path(last, sizeof(last)) && book_file_path_supported(last) &&
        !book_file_path_is_highlight_export(last)) {
        struct stat st;
        if (!stat(last, &st) && S_ISREG(st.st_mode) && st.st_size >= 0 && (uint64_t)st.st_size <= UINT32_MAX) {
            snprintf(s_current.path, sizeof(s_current.path), "%s", last);
            s_current.has_progress = book_progress_load(last, (uint32_t)st.st_size, &s_current.progress);
            title_for(&s_current);
        }
    }
    (void)book_progress_list(recent_visit,NULL);
    board_sd_info_t sd = {0};
    board_sd_get_info(&sd);
    if (sd.mounted) {
        if (!strcmp(app_settings_books_dir(), "/sdcard/books")) scan_root("/sdcard/book");
        scan_root(app_settings_books_dir());
    }
    if (book_store_flash_ready()) scan_root("/flash/books");
    for (int i=0;i<7;++i) {
        home_book_t *b=book_at(i);
        if (!b->path[0]) continue;
        title_for(b);
        char metadata_title[128];
        if (book_metadata_cached(b->path,metadata_title,sizeof(metadata_title),b->author,sizeof(b->author))==ESP_OK && metadata_title[0])
            copy_title(b->title,sizeof(b->title),metadata_title);
    }
    home_book_t *featured = s_current.path[0] ? &s_current : &s_recent[0];
    if (book_metadata_supported(featured->path) && pico_boot_asset_allowed(featured->path)) {
        char metadata_title[256];
        if (book_metadata_read(featured->path, metadata_title, sizeof(metadata_title),
                               featured->author, sizeof(featured->author)) != ESP_OK)
            featured->author[0] = 0;
        else if (metadata_title[0]) copy_title(featured->title,sizeof(featured->title),metadata_title);
    }
}

static void refresh_progress(void) {
    for (int i = 0; i < 7; ++i) {
        home_book_t *item = book_at(i);
        struct stat st;
        if (!item->path[0] || stat(item->path, &st) || !S_ISREG(st.st_mode) ||
            st.st_size < 0 || (uint64_t)st.st_size > UINT32_MAX) continue;
        item->has_progress = book_progress_load(item->path, (uint32_t)st.st_size, &item->progress);
    }
}

static void remember_scan_state(const board_sd_info_t *sd) {
    s_books_cache_valid = true;
    s_cached_store_revision = book_store_revision();
    s_cached_sd_present = sd->present;
    s_cached_sd_mounted = sd->mounted;
    snprintf(s_cached_books_dir, sizeof(s_cached_books_dir), "%s", app_settings_books_dir());
    s_cached_last_path[0] = 0;
    (void)book_progress_last_path(s_cached_last_path, sizeof(s_cached_last_path));
}

static home_book_t *book_at(int index) { return index ? &s_recent[index - 1] : &s_current; }
static void clear_cover_cache(void) {
    for (int i = 0; i < 7; ++i) {
        free(s_cover_cache[i].pixels);
        memset(&s_cover_cache[i], 0, sizeof(s_cover_cache[i]));
    }
    s_current.cover = NULL;
    for (int i = 0; i < 6; ++i) s_recent[i].cover = NULL;
}

void app_home_cover_mode_changed(void) {
    clear_cover_cache();
    home_library_cover_mode_changed();
    s_cover_next = 0;
}
static void restore_cover_cache(void) {
    bool used[7] = {0};
    int match[7];
    for (int i = 0; i < 7; ++i) {
        home_book_t *book = book_at(i);
        struct stat st;
        book->cover = NULL;
        match[i] = -1;
        if (!book->path[0] || stat(book->path, &st) || !S_ISREG(st.st_mode)) continue;
        for (int j = 0; j < 7; ++j) {
            home_cover_cache_t *cached = &s_cover_cache[j];
            if (used[j] || !cached->pixels || strcmp(book->path, cached->path) ||
                strcmp(book->title, cached->title) || strcmp(book->author, cached->author) ||
                st.st_size != cached->size || st.st_mtime != cached->modified) continue;
            match[i] = j;
            used[j] = true;
            break;
        }
    }
    for (int j = 0; j < 7; ++j) if (!used[j]) {
        free(s_cover_cache[j].pixels);
        memset(&s_cover_cache[j], 0, sizeof(s_cover_cache[j]));
    }
    for (int i = 0; i < 7; ++i) {
        int j = match[i];
        if (j < 0) {
            for (j = i; j < 7 && s_cover_cache[j].pixels; ++j) {}
        }
        if (j < 7 && j != i) {
            home_cover_cache_t swap = s_cover_cache[i];
            s_cover_cache[i] = s_cover_cache[j];
            s_cover_cache[j] = swap;
            for (int k = i + 1; k < 7; ++k) {
                if (match[k] == i) match[k] = j;
                else if (match[k] == j) match[k] = i;
            }
        }
        book_at(i)->cover = s_cover_cache[i].pixels;
        book_at(i)->cover_fast = s_cover_cache[i].fast;
        book_at(i)->cover_width=s_cover_cache[i].width;
        book_at(i)->cover_height=s_cover_cache[i].height;
    }
}

static unsigned s_cover_generation;
static bool s_cover_waiting;
static void home_cover_generation_begin(void) {
    s_cover_generation=book_cover_jobs_begin();
    home_library_cover_generation(s_cover_generation);
}
static bool load_cover(home_book_t *item,int slot) {
    s_cover_waiting=false;
    if(!pico_boot_asset_allowed(item->path))return false;
    book_cover_job_t request={.list=true,.natural=true,.fast=app_settings_main_fast_refresh(),
        .contrast=app_settings_system_contrast(),.phase=17};
    snprintf(request.path,sizeof(request.path),"%s",item->path);
    snprintf(request.title,sizeof(request.title),"%s",item->title);
    snprintf(request.author,sizeof(request.author),"%s",item->author);
    if(!s_cover_generation)home_cover_generation_begin();
    if(!book_cover_jobs_submit(s_cover_generation,0,&request)){
        home_cover_generation_begin();
        if(!book_cover_jobs_submit(s_cover_generation,0,&request))return false;
    }
    book_cover_result_t result={0};int state=book_cover_jobs_take(s_cover_generation,0,&result);
    if(!state){s_cover_waiting=true;return false;}if(state<0)return false;
    home_cover_cache_t *cached=&s_cover_cache[slot];free(cached->pixels);
    snprintf(cached->path,sizeof(cached->path),"%s",item->path);
    snprintf(cached->title,sizeof(cached->title),"%s",item->title);
    snprintf(cached->author,sizeof(cached->author),"%s",item->author);
    cached->size=result.size;cached->modified=result.modified;cached->pixels=result.pixels;
    cached->fast=result.fast;cached->width=result.width;cached->height=result.height;
    item->cover=result.pixels;item->cover_fast=result.fast;item->cover_width=result.width;item->cover_height=result.height;
    return true;
}

static void fit(char *text,int px,int width) {
    while(*text && ui_text_fixed_width_px(px,text)>width) {
        size_t n=strlen(text)-1;while(n&&((uint8_t)text[n]&0xc0)==0x80)--n;text[n]=0;
    }
}
static void label(uint8_t *fb,int x,int y,int px,const char *text,enum EpdFontFlags align,uint8_t gray) {
    if (gray >= 0xf0) ui_text_fixed_vc(fb,x,y,px,text,align,true);
    else ui_text_fixed_ink_vc(fb,x,y,px,text,align,gray);
}
static void label_on(uint8_t *fb,int x,int y,int px,const char *text,enum EpdFontFlags align,uint8_t gray,uint8_t background) {
    ui_text_fixed_context_aa_vc(fb,x,y,px,text,text,align,gray,background);
}
// 三像素边线均向内加粗，保持点击及局部刷新边界。/ Three-pixel rules grow inward, preserving hit and dirty bounds.
static void home_frame(uint8_t *fb,EpdRect box,int radius) {
    for(int i=0;i<3;++i)ui_draw_round_rect(fb,ui_inset_rect(box,i),radius>i?radius-i:0,0x30);
}
static home_book_t *featured(void) {return s_current.path[0]?&s_current:&s_recent[0];}
static void draw_cover_mode(uint8_t *fb,const home_book_t *item,EpdRect bounds,bool pressed,uint8_t style) {
    EpdRect box=bounds;
    if(item->cover&&item->cover_width&&item->cover_height) {
        unsigned w=item->cover_width,h=item->cover_height;
        if((uint64_t)w*box.height>(uint64_t)h*box.width)box.height=(uint64_t)box.width*h/w;
        else box.width=(uint64_t)box.height*w/h;
        box.x=bounds.x+(bounds.width-box.width)/2;box.y=bounds.y+bounds.height-box.height;
    }
    if(style==APP_HOME_READING_STYLE_LAYERED) {
        // 白色护边切口：让书封破格叠压在下方浅灰书摘带边缘，同时保留纯白按压外缘。
        // White halo cutout so the cover overlaps the lower tinted band cleanly while preserving a white press margin.
        ui_fill_round_rect_raw(fb,ui_inset_rect(box,-6),8,UI_GRAY_WHITE);
    }
    if(item->cover&&item->cover_width&&item->cover_height) {
        unsigned w=item->cover_width,h=item->cover_height;
        if (box.width > 0 && box.height > 0) {
            if (item->cover_fast) {
                const unsigned stride = (w + 7) / 8;
                for (int y = 0; y < box.height; ++y) {
                    const uint8_t *row = item->cover + ((unsigned)y * h / box.height) * stride;
                    for (int x = 0; x < box.width; ++x) {
                        const unsigned sx = (unsigned)x * w / box.width;
                        epd_draw_pixel(box.x+x, box.y+y, row[sx/8] & (1u << (sx&7)) ? 255 : 0, fb);
                    }
                }
            } else {
                const uint8_t contrast = app_settings_system_contrast();
                const image_gray_axis_t xs = image_gray_axis(w, box.width), ys = image_gray_axis(h, box.height);
                for (int y = 0; y < box.height; ++y) {
                    const image_gray_row_t row = image_gray_row(item->cover, w, ys, y);
                    for (int x = 0; x < box.width; ++x) {
                        const uint8_t tone = ui_image_cover_tone(image_gray_sample(row, xs, x), contrast);
                        epd_draw_pixel(box.x+x, box.y+y, ui_image_dither_gray(tone, box.x+x, box.y+y), fb);
                    }
                }
            }
        }
    } else ui_fill_rect_fast(box,0xe0,fb);
    if(style==APP_HOME_READING_STYLE_GALLERY) {
        // 浅纸投影与按压外缘分离，兼顾画廊立体感与纯白外缘反馈。
        // Offset light-paper drop shadow clear of the press outline.
        ui_fill_rect_fast((EpdRect){box.x+box.width+6,box.y+8,6,box.height-2},0xd0,fb);
        ui_fill_rect_fast((EpdRect){box.x+8,box.y+box.height+6,box.width+4,6},0xd0,fb);
        if(box.width>14&&box.height>8)ui_fill_rect_fast((EpdRect){box.x+10,box.y+2,1,box.height-4},0x80,fb);
        ui_draw_round_rect(fb,box,0,UI_GRAY_BLACK);
        ui_draw_round_rect(fb,ui_inset_rect(box,1),0,0x30);
    } else if(style==APP_HOME_READING_STYLE_LAYERED) {
        ui_draw_round_rect(fb,box,0,UI_GRAY_BLACK);
        ui_draw_round_rect(fb,ui_inset_rect(box,1),0,0x30);
    } else {
        // 错层纸页与按下外缘分开，避免反馈刷新改变装饰。/ Offset pages stay clear of the press outline.
        ui_fill_rect_fast((EpdRect){box.x+box.width+6,box.y+10,2,box.height-2},UI_GRAY_BLACK,fb);
        ui_fill_rect_fast((EpdRect){box.x+8,box.y+box.height+6,box.width,2},UI_GRAY_BLACK,fb);
        home_frame(fb,box,0);
    }
    // 按下只改白色外缘，避免用 DU 移动灰阶封面后留下旧底边。
    // Change only the white margin on press so DU never moves gray cover pixels or leaves their old bottom edge.
    if(pressed) {
        EpdRect frame=ui_inset_rect(box,-3);
        ui_draw_round_rect(fb,frame,0,UI_GRAY_BLACK);
        ui_draw_round_rect(fb,ui_inset_rect(frame,1),0,UI_GRAY_BLACK);
    }
}
static void draw_cover(uint8_t *fb,const home_book_t *item,EpdRect bounds,bool pressed) {
    draw_cover_mode(fb,item,bounds,pressed,APP_HOME_READING_STYLE_EDITORIAL);
}

static void avatar_prepare_state(void) {
    const char *path=app_settings_avatar_path();
    if(pico_boot_recovery()||!path[0]){ui_avatar_request("",60);s_avatar_ready=s_avatar_pending=false;s_avatar_path[0]=0;return;}
    if(strcmp(path,s_avatar_path))s_avatar_ready=false;
    snprintf(s_avatar_path,sizeof(s_avatar_path),"%s",path);
    ui_avatar_request(path,60);
    ui_avatar_state_t state=ui_avatar_poll(path,60,s_avatar);
    s_avatar_ready=state==UI_AVATAR_READY;s_avatar_pending=state==UI_AVATAR_PENDING;
}

static int title_lines(uint8_t *fb,int top,const char *text,uint8_t background) {
    char lines[2][128]={{0}};unsigned row=0;int px=40;
    for(const uint8_t *p=(const uint8_t *)text;*p&&row<2;) {
        unsigned n=*p<128?1:*p<0xe0?2:*p<0xf0?3:4;
        size_t used=strlen(lines[row]);
        if(strnlen((const char *)p,n)<n||used+n>=sizeof(lines[row]))break;
        memcpy(lines[row]+used,p,n);lines[row][used+n]=0;
        if(ui_text_fixed_context_width_px(px,lines[row],text)>400) {
            lines[row][used]=0;if(!used)break;
            bool closing=strchr(",.!?)]}",*p)!=NULL || (n==3&&p[0]==0xe3&&p[1]==0x80&&(p[2]==0x81||p[2]==0x82||p[2]==0x89||p[2]==0x91)) ||
                (n==3&&p[0]==0xef&&p[1]==0xbc&&(p[2]==0x8c||p[2]==0x89||p[2]==0x81||p[2]==0x9f));
            if(row==0&&closing) {
                size_t last=used-1;while(last&&((uint8_t)lines[0][last]&0xc0)==0x80)--last;
                memcpy(lines[1],lines[0]+last,used-last);lines[1][used-last]=0;lines[0][last]=0;
            }
            if(++row==2) {
                while(lines[1][0]&&ui_text_fixed_context_width_px(px,lines[1],text)>360) {
                    size_t len=strlen(lines[1])-1;while(len&&(lines[1][len]&0xc0)==0x80)--len;lines[1][len]=0;
                }
                strlcat(lines[1],"…",sizeof(lines[1]));break;
            }
            continue;
        }
        p+=n;
    }
    for(unsigned i=0;i<2;++i)if(lines[i][0])ui_text_fixed_context_aa_vc(fb,248,top+126+44*i,px,lines[i],text,EPD_DRAW_ALIGN_LEFT,0,background);
    return lines[1][0]?2:1;
}
static bool reading_closing_punct(const uint8_t *p,unsigned n) {
    return strchr(",.!?)]}",*p)!=NULL ||
        (n==3&&p[0]==0xe3&&p[1]==0x80&&(p[2]==0x81||p[2]==0x82||p[2]==0x89||p[2]==0x91||p[2]==0x8b||p[2]==0x8d||p[2]==0x8f)) ||
        (n==3&&p[0]==0xef&&p[1]==0xbc&&(p[2]==0x8c||p[2]==0x89||p[2]==0x81||p[2]==0x9f||p[2]==0x9a||p[2]==0x9b));
}
static int reading_wrap_text_widths(const char *text,int px,const int *widths,unsigned max_rows,char lines[][128],bool *truncated) {
    for(unsigned i=0;i<max_rows;++i)lines[i][0]=0;
    if(truncated)*truncated=false;
    if(!text||!*text||!max_rows||!widths)return 0;
    unsigned row=0;
    for(const uint8_t *p=(const uint8_t *)text;*p&&row<max_rows;) {
        if(*p=='\r'||*p=='\n'){++p;continue;}
        unsigned n=*p<128?1:*p<0xe0?2:*p<0xf0?3:4;
        size_t used=strlen(lines[row]);
        if(strnlen((const char *)p,n)<n||used+n>=124)break;
        memcpy(lines[row]+used,p,n);lines[row][used+n]=0;
        if(ui_text_fixed_width_px(px,lines[row])>widths[row]) {
            lines[row][used]=0;
            if(!used){p+=n;continue;}
            if(row+1<max_rows&&reading_closing_punct(p,n)) {
                size_t last=used-1;while(last&&((uint8_t)lines[row][last]&0xc0)==0x80)--last;
                if(last>0) {
                    memcpy(lines[row+1],lines[row]+last,used-last);
                    lines[row+1][used-last]=0;lines[row][last]=0;
                }
            }
            if(++row==max_rows) {
                if(truncated)*truncated=true;
                int ell_w=widths[max_rows-1]-ui_text_fixed_width_px(px,"…");
                if(ell_w<24)ell_w=widths[max_rows-1];
                while(lines[max_rows-1][0]&&ui_text_fixed_width_px(px,lines[max_rows-1])>ell_w) {
                    size_t len=strlen(lines[max_rows-1])-1;
                    while(len&&((uint8_t)lines[max_rows-1][len]&0xc0)==0x80)--len;
                    lines[max_rows-1][len]=0;
                }
                strlcat(lines[max_rows-1],"…",128);
                break;
            }
            continue;
        }
        p+=n;
    }
    int count=0;
    for(unsigned i=0;i<max_rows;++i)if(lines[i][0])count=(int)i+1;
    return count;
}
static void reading_draw_solid_cta(uint8_t *fb,EpdRect cta,int px) {
    ui_fill_round_rect_raw(fb,cta,cta.height/2,UI_GRAY_BLACK);
    int cy=cta.y+cta.height/2;
    int tw=ui_text_fixed_width_px(px,"继续阅读");
    int icon_px=px-2;
    int total=tw+6+icon_px;
    int sx=cta.x+(cta.width-total)/2;
    ui_text_title_ink_vc(fb,sx,cy,px,"继续阅读",NULL,EPD_DRAW_ALIGN_LEFT,15,0);
    ui_draw_icon(fb,sx+tw+6+icon_px/2,cy,icon_px,UI_ICON_CHEVRON_RIGHT,UI_GRAY_WHITE);
}
static void render_reading(uint8_t *fb,unsigned slot) __attribute__((unused));
static void render_reading_gallery(uint8_t *fb,unsigned slot) {
    // 样式二（方案 A）：封面画廊 · 左侧大封面 + 右侧纯黑极简排版与实心胶囊 + 底部大字纯黑竖线书摘
    // Style 1 (Proposal A): Cover-first gallery with large cover, crisp black typography, solid CTA and large quote.
    const int top=home_region(slot).y;
    home_book_t *b=featured();
    ui_fill_rect_fast((EpdRect){36,top,612,1},0xd0,fb);
    if(!b->path[0]) {
        ui_text_title_ink_vc(fb,342,top+230,24,"打开一本书后，会在这里继续阅读",NULL,EPD_DRAW_ALIGN_CENTER,0,15);
        return;
    }
    draw_cover_mode(fb,b,reading_cover_rect(slot),continue_card_pressed(slot),APP_HOME_READING_STYLE_GALLERY);
    const int rx=282,rw=366;
    ui_fill_round_rect_raw(fb,(EpdRect){rx,top+42,10,10},5,UI_GRAY_BLACK);
    ui_text_title_ink_vc(fb,rx+20,top+47,21,"正在阅读",NULL,EPD_DRAW_ALIGN_LEFT,0,15);

    char tlines[2][128];
    const int tw1[2]={rw,rw};
    int tpx=42;
    int trows=reading_wrap_text_widths(b->title,tpx,tw1,2,tlines,NULL);
    if(trows==2) {
        tpx=34;
        trows=reading_wrap_text_widths(b->title,tpx,tw1,2,tlines,NULL);
    }
    for(int i=0;i<trows;++i) {
        int ty=trows==1?top+106:top+90+i*38;
        ui_text_title_ink_vc(fb,rx,ty,tpx,tlines[i],b->title,EPD_DRAW_ALIGN_LEFT,0,15);
    }
    if(b->author[0]) {
        char author[128];snprintf(author,sizeof(author),"%s",b->author);fit(author,23,rw);
        ui_text_title_ink_vc(fb,rx,top+(trows==2?166:156),23,author,b->author,EPD_DRAW_ALIGN_LEFT,0,15);
    }

    unsigned pct=b->has_progress?b->progress.pct:0;if(pct>100)pct=100;
    ui_text_title_ink_vc(fb,rx,top+212,20,"阅读进度",NULL,EPD_DRAW_ALIGN_LEFT,0,15);
    char pct_s[16];snprintf(pct_s,sizeof(pct_s),"%u%%",pct);
    ui_text_title_ink_vc(fb,648,top+212,28,pct_s,NULL,EPD_DRAW_ALIGN_RIGHT,0,15);
    EpdRect track={rx,top+236,rw,8};
    ui_fill_round_rect_raw(fb,track,4,0xd0);
    if(pct) {
        int fw=(int)(rw*pct/100);
        if(fw<8)fw=8;
        ui_fill_round_rect_raw(fb,(EpdRect){track.x,track.y,fw,track.height},4,UI_GRAY_BLACK);
    }
    reading_draw_solid_cta(fb,(EpdRect){rx,top+268,rw,56},24);

    if(s_excerpt[0]) {
        char qlines[3][128];
        const int qw[3]={592,592,592};
        int qpx=34,qrows=0;
        bool trunc=false;
        qrows=reading_wrap_text_widths(s_excerpt,34,qw,2,qlines,&trunc);
        if(trunc) {
            qpx=30;
            qrows=reading_wrap_text_widths(s_excerpt,30,qw,3,qlines,&trunc);
        }
        if(trunc) {
            qpx=26;
            qrows=reading_wrap_text_widths(s_excerpt,26,qw,3,qlines,&trunc);
        }
        if(qrows>0) {
            int step=qpx+6;
            int span=(qrows-1)*step;
            int center_y=top+394;
            int start_y=center_y-span/2;
            if(start_y<top+352)start_y=top+352;
            int bar_top=start_y-qpx/2;
            int bar_h=span+qpx;
            if(bar_top<top+338)bar_top=top+338;
            if(bar_top+bar_h>top+448)bar_h=top+448-bar_top;
            ui_fill_rect_fast((EpdRect){36,bar_top,4,bar_h},UI_GRAY_BLACK,fb);
            for(int i=0;i<qrows;++i) {
                ui_text_title_ink_vc(fb,56,start_y+i*step,qpx,qlines[i],s_excerpt,EPD_DRAW_ALIGN_LEFT,0,15);
            }
        }
    }
}
static void render_reading_layered(uint8_t *fb,unsigned slot) {
    // 样式三（方案 D）：破格叠层 · 放大书名/作者/封面 + 精简下方浅灰书摘带与纯黑胶囊
    // Style 2 (Proposal D): Prominent title/author/overlapping cover with a compact tinted quote band and solid CTA.
    const int top=home_region(slot).y;
    home_book_t *b=featured();
    ui_fill_rect_fast((EpdRect){36,top,612,1},0xd0,fb);
    if(!b->path[0]) {
        ui_fill_round_rect_raw(fb,(EpdRect){36,top+96,612,320},22,0xcc);
        ui_text_title_ink_vc(fb,342,top+256,24,"打开一本书后，会在这里继续阅读",NULL,EPD_DRAW_ALIGN_CENTER,0,12);
        return;
    }

    // 先画下方精简浅灰书摘带（0xCC 实机清晰分层），再叠画右上放大版带纯白护边切口的封面 / Paint lower 0xCC band first, then larger overlapping cover.
    ui_fill_round_rect_raw(fb,(EpdRect){36,top+244,612,202},22,0xcc);

    const int lx=36,lw=402;
    ui_text_title_ink_vc(fb,lx,top+34,21,"正在阅读",NULL,EPD_DRAW_ALIGN_LEFT,0,15);
    char tlines[2][128];
    const int tw[2]={lw,lw};
    int tpx=46;
    int trows=reading_wrap_text_widths(b->title,tpx,tw,2,tlines,NULL);
    if(trows==2) {
        tpx=36;
        trows=reading_wrap_text_widths(b->title,tpx,tw,2,tlines,NULL);
    }
    for(int i=0;i<trows;++i) {
        int ty=trows==1?top+92:top+78+i*40;
        ui_text_title_ink_vc(fb,lx,ty,tpx,tlines[i],b->title,EPD_DRAW_ALIGN_LEFT,0,15);
    }
    if(b->author[0]) {
        char author[128];snprintf(author,sizeof(author),"%s",b->author);fit(author,26,lw);
        ui_text_title_ink_vc(fb,lx,top+(trows==2?158:150),26,author,b->author,EPD_DRAW_ALIGN_LEFT,0,15);
    }
    unsigned pct=b->has_progress?b->progress.pct:0;if(pct>100)pct=100;
    EpdRect track={lx,top+198,224,9};
    ui_fill_round_rect_raw(fb,track,4,0xd0);
    if(pct) {
        int fw=(int)(224*pct/100);
        if(fw<8)fw=8;
        ui_fill_round_rect_raw(fb,(EpdRect){track.x,track.y,fw,track.height},4,UI_GRAY_BLACK);
    }
    char pct_s[16];snprintf(pct_s,sizeof(pct_s),"%u%%",pct);
    ui_text_title_ink_vc(fb,274,top+202,26,pct_s,NULL,EPD_DRAW_ALIGN_LEFT,0,15);

    draw_cover_mode(fb,b,reading_cover_rect(slot),continue_card_pressed(slot),APP_HOME_READING_STYLE_LAYERED);

    if(s_excerpt[0]) {
        char qlines[3][128];
        const int qw[3]={376,564,564};
        int qpx=34,qrows=0;
        bool trunc=false;
        qrows=reading_wrap_text_widths(s_excerpt,34,qw,2,qlines,&trunc);
        if(trunc) {
            qpx=30;
            qrows=reading_wrap_text_widths(s_excerpt,30,qw,3,qlines,&trunc);
        }
        if(trunc) {
            qpx=26;
            qrows=reading_wrap_text_widths(s_excerpt,26,qw,3,qlines,&trunc);
        }
        int step=qpx+6;
        int start_y=qrows==1?top+302:qrows==2?top+282:top+266;
        for(int i=0;i<qrows;++i) {
            ui_text_title_ink_vc(fb,60,start_y+i*step,qpx,qlines[i],s_excerpt,EPD_DRAW_ALIGN_LEFT,0,12);
        }
        char meta[160];snprintf(meta,sizeof(meta),"《%s》 · %s",b->title,ui_tr("书摘"));
        fit(meta,21,396);
        ui_text_title_ink_vc(fb,60,top+410,21,meta,b->title,EPD_DRAW_ALIGN_LEFT,0,12);
    } else {
        char plines[2][128];
        const int pw[2]={376,564};
        int prows=reading_wrap_text_widths(ui_tr("翻过几页正文后，这里会留下一句书摘"),28,pw,2,plines,NULL);
        for(int i=0;i<prows;++i) {
            ui_text_title_ink_vc(fb,60,top+(prows==1?296:278+i*36),28,plines[i],NULL,EPD_DRAW_ALIGN_LEFT,0,12);
        }
        char meta[144];snprintf(meta,sizeof(meta),"《%s》",b->title);
        fit(meta,21,396);
        ui_text_title_ink_vc(fb,60,top+410,21,meta,b->title,EPD_DRAW_ALIGN_LEFT,0,12);
    }
    reading_draw_solid_cta(fb,(EpdRect){476,top+386,148,46},21);
}
static void render_reading(uint8_t *fb,unsigned slot) {
    const uint8_t style=app_home_reading_style();
    if(style==APP_HOME_READING_STYLE_GALLERY) {
        render_reading_gallery(fb,slot);
        return;
    }
    if(style==APP_HOME_READING_STYLE_LAYERED) {
        render_reading_layered(fb,slot);
        return;
    }
    const int top=home_region(slot).y;
    home_book_t *b=featured();
    label(fb,36,top+35,26,"最近阅读",EPD_DRAW_ALIGN_LEFT,0);
    ui_fill_rect_fast((EpdRect){36,top+61,86,5},UI_GRAY_BLACK,fb);
    ui_fill_rect_fast((EpdRect){122,top+64,526,2},UI_GRAY_BLACK,fb);
    for(int i=0;i<3;++i)ui_fill_rect_fast((EpdRect){608+i*12,top+22+i*4,5,24-i*4},UI_GRAY_BLACK,fb);
    if(b->path[0]) {
        draw_cover(fb,b,reading_cover_rect(slot),continue_card_pressed(slot));
        int rows=title_lines(fb,top,b->title,UI_GRAY_WHITE);
        if(b->author[0]) {
            char author[128];snprintf(author,sizeof(author),"%s",b->author);fit(author,25,400);
            label_on(fb,248,top+(rows==2?222:181),25,author,EPD_DRAW_ALIGN_LEFT,0,UI_GRAY_WHITE);
        }
        unsigned pct=b->has_progress?b->progress.pct:0;if(pct>100)pct=100;
        label_on(fb,248,top+245,20,"已读",EPD_DRAW_ALIGN_LEFT,0,UI_GRAY_WHITE);
        char value[16];snprintf(value,sizeof(value),"%u%%",pct);
        int px=64;while(px>32&&ui_text_fixed_width_px(px,value)>220)--px;
        label_on(fb,248,top+290,px,value,EPD_DRAW_ALIGN_LEFT,0,UI_GRAY_WHITE);
        EpdRect track={248,top+325,220,4};ui_fill_rect_fast(track,UI_GRAY_LIGHT,fb);
        track.width=220*pct/100;
        if(track.width)ui_fill_rect_fast(track,0,fb);
        label_on(fb,612,top+322,27,"继续阅读",EPD_DRAW_ALIGN_RIGHT,0,UI_GRAY_WHITE);
        ui_draw_icon(fb,635,top+322,25,UI_ICON_CHEVRON_RIGHT,0);
    } else label_on(fb,342,top+230,23,"打开一本书后，会在这里继续阅读",EPD_DRAW_ALIGN_CENTER,0,UI_GRAY_WHITE);
    if(s_excerpt[0]) {
        for(int i=0;i<2;++i) {
            ui_fill_rect_fast((EpdRect){36+i*14,top+352,9,14},UI_GRAY_BLACK,fb);
            ui_fill_rect_fast((EpdRect){36+i*14,top+366,4,4},UI_GRAY_BLACK,fb);
        }
        ui_fill_rect_fast((EpdRect){84,top+359,564,2},UI_GRAY_LIGHT,fb);
        char qlines[2][128];
        const int qw[2]={612,612};
        int qpx=34,qrows=0;
        bool trunc=false;
        qrows=reading_wrap_text_widths(s_excerpt,34,qw,2,qlines,&trunc);
        if(trunc) {
            qpx=30;
            qrows=reading_wrap_text_widths(s_excerpt,30,qw,2,qlines,&trunc);
        }
        if(trunc) {
            qpx=26;
            qrows=reading_wrap_text_widths(s_excerpt,26,qw,2,qlines,&trunc);
        }
        int step=qpx+6;
        for(int i=0;i<qrows;++i) {
            int qy=qrows==1?top+410:top+(qpx>=34?392:qpx>=30?394:396)+i*step;
            label_on(fb,36,qy,qpx,qlines[i],EPD_DRAW_ALIGN_LEFT,0,UI_GRAY_WHITE);
        }
    }
}
static void render_reading_bento(uint8_t *fb, EpdRect slot, bool pressed) {
    const ui_home_card_size_t sz = ui_home_card_size_for_rect(slot);
    const EpdRect card = ui_home_card_begin(fb, slot);
    const int left = card.x, top = card.y, w = card.width, h = card.height;
    home_book_t *b = featured();

    if (sz == UI_HOME_SIZE_1X1) {
        if (!b->path[0]) {
            ui_text_title_ink_vc(fb, left + w / 2, top + h / 2, 21, "暂无在读书籍", NULL, EPD_DRAW_ALIGN_CENTER, 0, 15);
            ui_home_card_end(fb, slot);
            return;
        }
        draw_cover_mode(fb, b, reading_cover_rect_for(slot), pressed, APP_HOME_READING_STYLE_EDITORIAL);
        const int rx = left + 124, rw = w - 142;
        ui_text_title_ink_vc(fb, rx, top + 34, 18, "最近阅读", NULL, EPD_DRAW_ALIGN_LEFT, 0, 15);
        char tlines[2][128];
        const int tw[2] = {rw, rw};
        int trows = reading_wrap_text_widths(b->title, 22, tw, 2, tlines, NULL);
        for (int i = 0; i < trows; ++i) {
            ui_text_title_ink_vc(fb, rx, top + 68 + i * 28, 22, tlines[i], b->title, EPD_DRAW_ALIGN_LEFT, 0, 15);
        }
        unsigned pct = b->has_progress ? b->progress.pct : 0;
        if (pct > 100) pct = 100;
        char pct_s[24];
        snprintf(pct_s, sizeof(pct_s), ui_tr("已读 %u%%"), pct);
        ui_text_title_ink_vc(fb, rx, top + 144, 21, pct_s, NULL, EPD_DRAW_ALIGN_LEFT, 0, 15);
        EpdRect track = {rx, top + 168, rw, 7};
        ui_fill_round_rect_raw(fb, track, 3, 0xd0);
        if (pct) {
            int fw = (int)(rw * pct / 100);
            if (fw < 7) fw = 7;
            ui_fill_round_rect_raw(fb, (EpdRect){track.x, track.y, fw, track.height}, 3, UI_GRAY_BLACK);
        }
        ui_home_card_end(fb, slot);
        return;
    }

    if (sz == UI_HOME_SIZE_2X1) {
        if (!b->path[0]) {
            ui_text_title_ink_vc(fb, left + w / 2, top + h / 2, 23, "打开一本书后，会在这里继续阅读", NULL, EPD_DRAW_ALIGN_CENTER, 0, 15);
            ui_home_card_end(fb, slot);
            return;
        }
        draw_cover_mode(fb, b, reading_cover_rect_for(slot), pressed, APP_HOME_READING_STYLE_GALLERY);
        const int rx = left + 158, rw = w - 182;
        ui_fill_round_rect_raw(fb, (EpdRect){rx, top + 28, 8, 8}, 4, UI_GRAY_BLACK);
        ui_text_title_ink_vc(fb, rx + 16, top + 32, 19, "正在阅读", NULL, EPD_DRAW_ALIGN_LEFT, 0, 15);
        char tlines[2][128];
        const int tw[2] = {rw, rw};
        int tpx = 30;
        int trows = reading_wrap_text_widths(b->title, tpx, tw, 2, tlines, NULL);
        if (trows == 2) {
            tpx = 26;
            trows = reading_wrap_text_widths(b->title, tpx, tw, 2, tlines, NULL);
        }
        for (int i = 0; i < trows; ++i) {
            int ty = trows == 1 ? top + 74 : top + 64 + i * 32;
            ui_text_title_ink_vc(fb, rx, ty, tpx, tlines[i], b->title, EPD_DRAW_ALIGN_LEFT, 0, 15);
        }
        if (b->author[0]) {
            char author[128];
            snprintf(author, sizeof(author), "%s", b->author);
            fit(author, 21, rw);
            ui_text_title_ink_vc(fb, rx, top + (trows == 2 ? 128 : 114), 21, author, b->author, EPD_DRAW_ALIGN_LEFT, 0, 15);
        }
        unsigned pct = b->has_progress ? b->progress.pct : 0;
        if (pct > 100) pct = 100;
        EpdRect track = {rx, top + 168, rw - 176, 8};
        ui_fill_round_rect_raw(fb, track, 4, 0xd0);
        if (pct) {
            int fw = (int)(track.width * pct / 100);
            if (fw < 8) fw = 8;
            ui_fill_round_rect_raw(fb, (EpdRect){track.x, track.y, fw, track.height}, 4, UI_GRAY_BLACK);
        }
        char pct_s[16];
        snprintf(pct_s, sizeof(pct_s), "%u%%", pct);
        ui_text_title_ink_vc(fb, track.x + track.width + 14, top + 172, 22, pct_s, NULL, EPD_DRAW_ALIGN_LEFT, 0, 15);
        reading_draw_solid_cta(fb, (EpdRect){left + w - 148, top + 152, 126, 40}, 19);
        ui_home_card_end(fb, slot);
        return;
    }

    if (sz == UI_HOME_SIZE_1X2) {
        if (!b->path[0]) {
            ui_text_title_ink_vc(fb, left + w / 2, top + h / 2, 22, "打开一本书后\n会在这里继续阅读", NULL, EPD_DRAW_ALIGN_CENTER, 0, 15);
            ui_home_card_end(fb, slot);
            return;
        }
        draw_cover_mode(fb, b, reading_cover_rect_for(slot), pressed, APP_HOME_READING_STYLE_GALLERY);
        const int pad = 20, rw = w - pad * 2;
        char tlines[2][128];
        const int tw[2] = {rw, rw};
        int tpx = 26;
        int trows = reading_wrap_text_widths(b->title, tpx, tw, 2, tlines, NULL);
        for (int i = 0; i < trows; ++i) {
            ui_text_title_ink_vc(fb, left + w / 2, top + 266 + i * 32, tpx, tlines[i], b->title, EPD_DRAW_ALIGN_CENTER, 0, 15);
        }
        if (b->author[0]) {
            char author[128];
            snprintf(author, sizeof(author), "%s", b->author);
            fit(author, 20, rw);
            ui_text_title_ink_vc(fb, left + w / 2, top + (trows == 2 ? 330 : 306), 20, author, b->author, EPD_DRAW_ALIGN_CENTER, 0, 15);
        }
        unsigned pct = b->has_progress ? b->progress.pct : 0;
        if (pct > 100) pct = 100;
        EpdRect track = {left + pad, top + 360, rw - 62, 8};
        ui_fill_round_rect_raw(fb, track, 4, 0xd0);
        if (pct) {
            int fw = (int)(track.width * pct / 100);
            if (fw < 8) fw = 8;
            ui_fill_round_rect_raw(fb, (EpdRect){track.x, track.y, fw, track.height}, 4, UI_GRAY_BLACK);
        }
        char pct_s[16];
        snprintf(pct_s, sizeof(pct_s), "%u%%", pct);
        ui_text_title_ink_vc(fb, left + w - pad, top + 364, 21, pct_s, NULL, EPD_DRAW_ALIGN_RIGHT, 0, 15);
        reading_draw_solid_cta(fb, (EpdRect){left + pad, top + h - 62, rw, 44}, 21);
        ui_home_card_end(fb, slot);
        return;
    }

    // UI_HOME_SIZE_2X2 (628x452 Bento card with 3 switchable styles)
    const uint8_t style = app_home_reading_style();
    const int pad = 24;
    if (!b->path[0]) {
        ui_text_title_ink_vc(fb, left + w / 2, top + h / 2, 24, "打开一本书后，会在这里继续阅读", NULL, EPD_DRAW_ALIGN_CENTER, 0, 15);
        ui_home_card_end(fb, slot);
        return;
    }
    if (style == APP_HOME_READING_STYLE_GALLERY) {
        draw_cover_mode(fb, b, reading_cover_rect_for(slot), pressed, APP_HOME_READING_STYLE_GALLERY);
        const int rx = left + 248, rw = w - 272;
        ui_fill_round_rect_raw(fb, (EpdRect){rx, top + 36, 10, 10}, 5, UI_GRAY_BLACK);
        ui_text_title_ink_vc(fb, rx + 20, top + 41, 20, "正在阅读", NULL, EPD_DRAW_ALIGN_LEFT, 0, 15);
        char tlines[2][128];
        const int tw1[2] = {rw, rw};
        int tpx = 38;
        int trows = reading_wrap_text_widths(b->title, tpx, tw1, 2, tlines, NULL);
        if (trows == 2) {
            tpx = 32;
            trows = reading_wrap_text_widths(b->title, tpx, tw1, 2, tlines, NULL);
        }
        for (int i = 0; i < trows; ++i) {
            int ty = trows == 1 ? top + 98 : top + 82 + i * 36;
            ui_text_title_ink_vc(fb, rx, ty, tpx, tlines[i], b->title, EPD_DRAW_ALIGN_LEFT, 0, 15);
        }
        if (b->author[0]) {
            char author[128];
            snprintf(author, sizeof(author), "%s", b->author);
            fit(author, 22, rw);
            ui_text_title_ink_vc(fb, rx, top + (trows == 2 ? 156 : 146), 22, author, b->author, EPD_DRAW_ALIGN_LEFT, 0, 15);
        }
        unsigned pct = b->has_progress ? b->progress.pct : 0;
        if (pct > 100) pct = 100;
        ui_text_title_ink_vc(fb, rx, top + 196, 19, "阅读进度", NULL, EPD_DRAW_ALIGN_LEFT, 0, 15);
        char pct_s[16];
        snprintf(pct_s, sizeof(pct_s), "%u%%", pct);
        ui_text_title_ink_vc(fb, left + w - pad, top + 196, 26, pct_s, NULL, EPD_DRAW_ALIGN_RIGHT, 0, 15);
        EpdRect track = {rx, top + 218, rw, 8};
        ui_fill_round_rect_raw(fb, track, 4, 0xd0);
        if (pct) {
            int fw = (int)(rw * pct / 100);
            if (fw < 8) fw = 8;
            ui_fill_round_rect_raw(fb, (EpdRect){track.x, track.y, fw, track.height}, 4, UI_GRAY_BLACK);
        }
        reading_draw_solid_cta(fb, (EpdRect){rx, top + 248, rw, 52}, 22);
        if (s_excerpt[0]) {
            char qlines[3][128];
            const int qw[3] = {w - pad * 2 - 20, w - pad * 2 - 20, w - pad * 2 - 20};
            int qpx = 30, qrows = 0;
            bool trunc = false;
            qrows = reading_wrap_text_widths(s_excerpt, 30, qw, 2, qlines, &trunc);
            if (trunc) { qpx = 26; qrows = reading_wrap_text_widths(s_excerpt, 26, qw, 3, qlines, &trunc); }
            if (qrows > 0) {
                int step = qpx + 5;
                int span = (qrows - 1) * step;
                int start_y = top + 374 - span / 2;
                if (start_y < top + 332) start_y = top + 332;
                int bar_top = start_y - qpx / 2;
                int bar_h = span + qpx;
                if (bar_top + bar_h > top + h - 16) bar_h = top + h - 16 - bar_top;
                ui_fill_rect_fast((EpdRect){left + pad, bar_top, 4, bar_h}, UI_GRAY_BLACK, fb);
                for (int i = 0; i < qrows; ++i) {
                    ui_text_title_ink_vc(fb, left + pad + 18, start_y + i * step, qpx, qlines[i], s_excerpt, EPD_DRAW_ALIGN_LEFT, 0, 15);
                }
            }
        }
    } else if (style == APP_HOME_READING_STYLE_LAYERED) {
        ui_fill_round_rect_raw(fb, (EpdRect){left + 16, top + 234, w - 32, h - 250}, 16, 0xcc);
        const int lx = left + pad, lw = w - 238;
        ui_text_title_ink_vc(fb, lx, top + 32, 20, "正在阅读", NULL, EPD_DRAW_ALIGN_LEFT, 0, 15);
        char tlines[2][128];
        const int tw[2] = {lw, lw};
        int tpx = 40;
        int trows = reading_wrap_text_widths(b->title, tpx, tw, 2, tlines, NULL);
        if (trows == 2) { tpx = 32; trows = reading_wrap_text_widths(b->title, tpx, tw, 2, tlines, NULL); }
        for (int i = 0; i < trows; ++i) {
            ui_text_title_ink_vc(fb, lx, trows == 1 ? top + 86 : top + 72 + i * 36, tpx, tlines[i], b->title, EPD_DRAW_ALIGN_LEFT, 0, 15);
        }
        if (b->author[0]) {
            char author[128];
            snprintf(author, sizeof(author), "%s", b->author);
            fit(author, 24, lw);
            ui_text_title_ink_vc(fb, lx, top + (trows == 2 ? 148 : 140), 24, author, b->author, EPD_DRAW_ALIGN_LEFT, 0, 15);
        }
        unsigned pct = b->has_progress ? b->progress.pct : 0;
        if (pct > 100) pct = 100;
        EpdRect track = {lx, top + 188, 210, 8};
        ui_fill_round_rect_raw(fb, track, 4, 0xd0);
        if (pct) {
            int fw = (int)(210 * pct / 100);
            if (fw < 8) fw = 8;
            ui_fill_round_rect_raw(fb, (EpdRect){track.x, track.y, fw, track.height}, 4, UI_GRAY_BLACK);
        }
        char pct_s[16];
        snprintf(pct_s, sizeof(pct_s), "%u%%", pct);
        ui_text_title_ink_vc(fb, lx + 224, top + 192, 24, pct_s, NULL, EPD_DRAW_ALIGN_LEFT, 0, 15);
        draw_cover_mode(fb, b, reading_cover_rect_for(slot), pressed, APP_HOME_READING_STYLE_LAYERED);
        if (s_excerpt[0]) {
            char qlines[3][128];
            const int qw[3] = {w - 260, w - 72, w - 72};
            int qpx = 30, qrows = 0;
            bool trunc = false;
            qrows = reading_wrap_text_widths(s_excerpt, 30, qw, 2, qlines, &trunc);
            if (trunc) { qpx = 25; qrows = reading_wrap_text_widths(s_excerpt, 25, qw, 3, qlines, &trunc); }
            int step = qpx + 5;
            int start_y = qrows == 1 ? top + 292 : qrows == 2 ? top + 272 : top + 256;
            for (int i = 0; i < qrows; ++i) {
                ui_text_title_ink_vc(fb, left + 36, start_y + i * step, qpx, qlines[i], s_excerpt, EPD_DRAW_ALIGN_LEFT, 0, 12);
            }
        }
        char meta[160];
        snprintf(meta, sizeof(meta), "《%s》", b->title);
        fit(meta, 20, w - 230);
        ui_text_title_ink_vc(fb, left + 36, top + h - 42, 20, meta, b->title, EPD_DRAW_ALIGN_LEFT, 0, 12);
        reading_draw_solid_cta(fb, (EpdRect){left + w - 172, top + h - 64, 140, 44}, 20);
    } else {
        // Editorial 书刊样式 inside Bento 2x2
        label(fb, left + pad, top + 32, 25, "最近阅读", EPD_DRAW_ALIGN_LEFT, 0);
        ui_fill_rect_fast((EpdRect){left + pad, top + 56, 82, 4}, UI_GRAY_BLACK, fb);
        ui_fill_rect_fast((EpdRect){left + pad + 82, top + 58, w - pad * 2 - 82, 2}, UI_GRAY_BLACK, fb);
        draw_cover(fb, b, reading_cover_rect_for(slot), pressed);
        const int rx = left + 224, rw = w - 248;
        char tlines[2][128];
        const int tw[2] = {rw, rw};
        int tpx = 36;
        int trows = reading_wrap_text_widths(b->title, tpx, tw, 2, tlines, NULL);
        if (trows == 2) { tpx = 32; trows = reading_wrap_text_widths(b->title, tpx, tw, 2, tlines, NULL); }
        for (int i = 0; i < trows; ++i) {
            label_on(fb, rx, top + 114 + i * 38, tpx, tlines[i], EPD_DRAW_ALIGN_LEFT, 0, UI_GRAY_WHITE);
        }
        if (b->author[0]) {
            char author[128];
            snprintf(author, sizeof(author), "%s", b->author);
            fit(author, 23, rw);
            label_on(fb, rx, top + (trows == 2 ? 196 : 164), 23, author, EPD_DRAW_ALIGN_LEFT, 0, UI_GRAY_WHITE);
        }
        unsigned pct = b->has_progress ? b->progress.pct : 0;
        if (pct > 100) pct = 100;
        label_on(fb, rx, top + 228, 19, "已读", EPD_DRAW_ALIGN_LEFT, 0, UI_GRAY_WHITE);
        char value[16];
        snprintf(value, sizeof(value), "%u%%", pct);
        label_on(fb, rx, top + 270, 56, value, EPD_DRAW_ALIGN_LEFT, 0, UI_GRAY_WHITE);
        EpdRect track = {rx, top + 304, 200, 4};
        ui_fill_rect_fast(track, UI_GRAY_LIGHT, fb);
        track.width = 200 * pct / 100;
        if (track.width) ui_fill_rect_fast(track, 0, fb);
        label_on(fb, left + w - pad - 24, top + 300, 24, "继续阅读", EPD_DRAW_ALIGN_RIGHT, 0, UI_GRAY_WHITE);
        ui_draw_icon(fb, left + w - pad - 4, top + 300, 22, UI_ICON_CHEVRON_RIGHT, 0);
        if (s_excerpt[0]) {
            ui_fill_rect_fast((EpdRect){left + pad, top + 336, w - pad * 2, 1}, UI_GRAY_LIGHT, fb);
            char qlines[2][128];
            const int qw[2] = {w - pad * 2, w - pad * 2};
            int qpx = 30, qrows = 0;
            bool trunc = false;
            qrows = reading_wrap_text_widths(s_excerpt, 30, qw, 2, qlines, &trunc);
            if (trunc) { qpx = 26; qrows = reading_wrap_text_widths(s_excerpt, 26, qw, 2, qlines, &trunc); }
            for (int i = 0; i < qrows; ++i) {
                int qy = qrows == 1 ? top + 388 : top + 370 + i * (qpx + 6);
                label_on(fb, left + pad, qy, qpx, qlines[i], EPD_DRAW_ALIGN_LEFT, 0, UI_GRAY_WHITE);
            }
        }
    }
    ui_home_card_end(fb, slot);
}

static void render_widget_item(uint8_t *fb, const app_home_grid_item_t *it) {
    EpdRect region = home_item_rect(it);
    ui_fill_rect_fast(region, UI_GRAY_WHITE, fb);
    switch (it->widget) {
    case APP_HOME_WIDGET_READING:
        render_reading_bento(fb, region, !s_edit_mode && continue_card_pressed_rect(region));
        break;
    case APP_HOME_WIDGET_WEATHER:
        ui_weather_draw(fb, region, s_weather_tomorrow, app_weather_view(), app_weather_now());
        break;
    case APP_HOME_WIDGET_JOURNAL:
        ui_reading_journal_widget(fb, region, app_reading_journal_model(), app_reading_journal_today(),
                                  (reading_stats_style_t)app_home_stats_style(), app_reading_journal_notice());
        break;
    case APP_HOME_WIDGET_MINI_LIBRARY: {
        home_library_view_t v = home_library_view();
        ui_mini_library_frame_t frame = s_edit_mode ? (ui_mini_library_frame_t){v.selected, 256, 256, false} : mini_frame();
        ui_mini_library_draw(fb, region, &v, frame);
        break;
    }
    default:
        break;
    }
}

static app_redraw_t redraw_widgets(app_home_widget_t widget) {
    s_widget_dirty = 0;
    const app_home_grid_t *grid = app_home_grid_get();
    int idx = app_home_grid_find_widget(grid, widget);
    if (idx < 0) return APP_REDRAW_NONE;
    s_area = home_item_rect(&grid->items[idx]);
    s_widget_dirty = 1u << (unsigned)idx;
    // 后台书目或封面任务在途时保留脏区、暂缓推屏，待其退出后由 tick 补刷。
    // Keep the dirty slot and defer presenting while catalog or cover workers run so tick paints after they drain.
    return !home_book_work_running() ? APP_REDRAW_AREA : APP_REDRAW_NONE;
}
static app_redraw_t mini_select(unsigned index) {
    home_library_view_t v=home_library_view();
    if(index>=v.count || index==v.selected)return APP_REDRAW_NONE;
    s_mini_from=v.selected;home_library_select(index);
    s_mini_motion=MINI_SELECT;s_mini_step=1;s_mini_due=0;
    return redraw_widgets(APP_HOME_WIDGET_MINI_LIBRARY);
}
static void mini_presented(app_ctx_t *ctx) {
    switch(s_mini_motion) {
    case MINI_SELECT: if(++s_mini_step>3)s_mini_motion=MINI_SETTLE;break;
    case MINI_CLOSE: if(++s_mini_step>2){s_mini_motion=MINI_WAIT;home_library_shuffle();}break;
    case MINI_OPEN: if(++s_mini_step>2)s_mini_motion=MINI_SETTLE;break;
    case MINI_SETTLE: mini_cancel();break;
    default: break;
    }
    s_mini_due=ctx->now_ms+40;
}
static ui_header_bg_protect_t home_header_protect(bool include_avatar, bool include_streak) {
    ui_header_bg_protect_t p = {0};
    if (include_avatar) {
        p.has_circle = true;
        p.circle_cx = 618;
        p.circle_cy = 118;
        p.circle_r = 30;
    }
    if (include_streak && app_home_streak_visible()) {
        p.rect_count = ui_reading_streak_spine_rects(&s_streak, p.rects);
    }
    return p;
}
extern const app_desc_t app_dashboard;

void app_dashboard_open_edit(app_ctx_t *ctx) {
    if (!ctx) return;
    s_edit_open_requested = true;
    ctx->request_app = &app_dashboard;
}

static int home_header_bg_height(void) {
    return HOME_REGION_TOP;
}
static int home_header_bg_fade(void) {
    return 64;
}

/* ---- 首页 1:1 编辑态共用几何与绘制 / 1:1 Home Edit Mode Geometry & Painting ---- */

static EpdRect edit_preset_btn(void) { return (EpdRect){316, 94, 102, 52}; }
static EpdRect edit_appear_btn(void) { return (EpdRect){428, 94, 102, 52}; }
static EpdRect edit_done_btn(void)   { return (EpdRect){540, 94, 116, 52}; }
static EpdRect edit_size_btn(unsigned idx) {
    return (EpdRect){28 + (int)idx * 90, 1134, 82, 56};
}
static EpdRect edit_move_btn(void) { return (EpdRect){414, 1134, 114, 56}; }
static EpdRect edit_remove_btn(void) { return (EpdRect){538, 1134, 118, 56}; }
static EpdRect edit_cancel_move_btn(void) { return (EpdRect){500, 1134, 156, 56}; }
static EpdRect empty_home_cta_rect(void) { return (EpdRect){212, 608, 260, 58}; }
static EpdRect edit_sheet_box(void) {
    return s_edit_sheet == HOME_EDIT_SHEET_PRESET
        ? (EpdRect){28, 520, 628, 572}
        : (EpdRect){28, 636, 628, 456};
}
static EpdRect edit_sheet_close_btn(void) {
    EpdRect b = edit_sheet_box();
    return (EpdRect){b.x + b.width - 60, b.y + 12, 48, 48};
}

static const char *home_widget_name(app_home_widget_t w) {
    switch (w) {
    case APP_HOME_WIDGET_READING: return "最近阅读";
    case APP_HOME_WIDGET_MINI_LIBRARY: return "迷你书库";
    case APP_HOME_WIDGET_WEATHER: return "天气预报";
    case APP_HOME_WIDGET_JOURNAL: return "阅读统计";
    default: return "留白";
    }
}

static const char *home_widget_desc(app_home_widget_t w) {
    switch (w) {
    case APP_HOME_WIDGET_READING: return "当前在读书籍封面、进度与书摘";
    case APP_HOME_WIDGET_MINI_LIBRARY: return "随机荐书或最近打开书匣";
    case APP_HOME_WIDGET_WEATHER: return "所在城市今日与明日天气预报";
    case APP_HOME_WIDGET_JOURNAL: return "今日阅读时长、热力图与趋势";
    default: return "";
    }
}

static const app_home_widget_t k_edit_real_widgets[4] = {
    APP_HOME_WIDGET_READING,
    APP_HOME_WIDGET_MINI_LIBRARY,
    APP_HOME_WIDGET_WEATHER,
    APP_HOME_WIDGET_JOURNAL,
};

static const uint8_t k_edit_sizes[4][2] = {{1, 1}, {2, 1}, {1, 2}, {2, 2}};
static const char *const k_edit_size_labels[4] = {"1×1", "2×1", "1×2", "2×2"};
static const char *const k_preset_names[APP_HOME_PRESET_COUNT] = {
    "全能四件套", "错落四件套", "双栏四件套", "经典双大卡"
};
static const char *const k_preset_descs[APP_HOME_PRESET_COUNT] = {
    "2×2 阅读 + 2×1 天气 + 1×1 统计与书库",
    "2×2 阅读 + 1×2 天气 + 1×1 统计与书库",
    "1×2 阅读与书库 + 2×1 天气与统计",
    "2×2 最近阅读 + 2×2 天气预报"
};

static void draw_stroke_round(uint8_t *fb, EpdRect r, int radius, int thickness, uint8_t color) {
    for (int i = 0; i < thickness; ++i) {
        ui_draw_round_rect_raw(fb, ui_inset_rect(r, i), radius > i ? radius - i : 0, color);
    }
}

static void draw_pill_btn(uint8_t *fb, EpdRect r, const char *text_s, bool solid, bool disabled) {
    int rad = r.height / 2;
    if (solid) {
        ui_fill_round_rect_raw(fb, r, rad, UI_GRAY_BLACK);
        ui_text_fixed_vc(fb, r.x + r.width / 2, r.y + r.height / 2, 22, text_s, EPD_DRAW_ALIGN_CENTER, true);
    } else {
        ui_fill_round_rect_raw(fb, r, rad, UI_GRAY_WHITE);
        draw_stroke_round(fb, r, rad, disabled ? 1 : 2, disabled ? 0xC0 : 0x30);
        if (disabled) {
            ui_text_fixed_ink_vc(fb, r.x + r.width / 2, r.y + r.height / 2, 22, text_s, EPD_DRAW_ALIGN_CENTER, 0x90);
        } else {
            ui_text_fixed_vc(fb, r.x + r.width / 2, r.y + r.height / 2, 22, text_s, EPD_DRAW_ALIGN_CENTER, false);
        }
    }
}

static void draw_preset_mini_preview(uint8_t *fb, EpdRect box, app_home_preset_t preset) {
    ui_fill_round_rect_raw(fb, box, 10, 0xF0);
    ui_draw_round_rect_raw(fb, box, 10, 0x90);
    app_home_grid_t g;
    app_home_grid_preset(preset, &g);
    const int pad = 6, gap = 3;
    int cw = (box.width - pad * 2 - gap) / 2;
    int ch = (box.height - pad * 2 - gap * 3) / 4;
    for (unsigned i = 0; i < g.count; ++i) {
        const app_home_grid_item_t *it = &g.items[i];
        EpdRect cell = {
            box.x + pad + (int)it->col * (cw + gap),
            box.y + pad + (int)it->row * (ch + gap),
            (int)it->w * cw + ((int)it->w - 1) * gap,
            (int)it->h * ch + ((int)it->h - 1) * gap,
        };
        ui_fill_round_rect_raw(fb, cell, 4, it->widget == APP_HOME_WIDGET_READING ? 0x30 : 0xFF);
        ui_draw_round_rect_raw(fb, cell, 4, 0x30);
    }
}

static void render_edit_header(uint8_t *fb) {
    ui_fill_rect_fast((EpdRect){0, 72, 684, HOME_REGION_TOP - 72}, UI_GRAY_WHITE, fb);
    ui_text_title_bold_vc(fb, 28, 120, 32, "编辑首页", NULL, EPD_DRAW_ALIGN_LEFT);
    draw_pill_btn(fb, edit_preset_btn(), "模板", false, false);
    draw_pill_btn(fb, edit_appear_btn(), "外观", false, false);
    draw_pill_btn(fb, edit_done_btn(), "完成", true, false);
    ui_fill_rect_fast((EpdRect){28, HOME_REGION_TOP - 2, 628, 1}, 0xD0, fb);
}

static void render_edit_canvas_overlays(uint8_t *fb, const app_home_grid_t *grid) {
    const int card_r = ui_home_card_radius();
    uint8_t occ = app_home_grid_mask_except(grid, -1);
    for (unsigned r = 0; r < APP_HOME_GRID_ROWS; ++r) {
        for (unsigned c = 0; c < APP_HOME_GRID_COLS; ++c) {
            if (occ & (1u << (r * APP_HOME_GRID_COLS + c))) continue;
            EpdRect cell = ui_home_card_face_rect(ui_home_grid_rect(c, r, 1, 1));
            bool move_ok = s_edit_moving && s_edit_selected >= 0 &&
                           app_home_grid_plan_move(grid, (unsigned)s_edit_selected, c, r, NULL);
            ui_fill_round_rect_raw(fb, cell, card_r, move_ok ? 0xF0 : UI_GRAY_WHITE);
            draw_stroke_round(fb, cell, card_r, move_ok ? 2 : 1, move_ok ? UI_GRAY_BLACK : 0xA0);
            if (move_ok) {
                ui_text_fixed_vc(fb, cell.x + cell.width / 2, cell.y + cell.height / 2, 24, "移至此", EPD_DRAW_ALIGN_CENTER, false);
            } else {
                int cx = cell.x + cell.width / 2, cy = cell.y + cell.height / 2;
                ui_fill_rect_fast((EpdRect){cx - 14, cy - 2, 28, 4}, 0x70, fb);
                ui_fill_rect_fast((EpdRect){cx - 2, cy - 14, 4, 28}, 0x70, fb);
            }
        }
    }
    if (s_edit_selected >= 0 && (unsigned)s_edit_selected < grid->count) {
        const app_home_grid_item_t *sel = &grid->items[s_edit_selected];
        EpdRect sel_r = ui_home_card_face_rect(home_item_rect(sel));
        draw_stroke_round(fb, sel_r, card_r, 5, UI_GRAY_BLACK);
        if (s_edit_moving) {
            for (unsigned i = 0; i < grid->count; ++i) {
                if ((int)i == s_edit_selected) continue;
                const app_home_grid_item_t *other = &grid->items[i];
                if (other->w == sel->w && other->h == sel->h) {
                    EpdRect or = ui_home_card_face_rect(home_item_rect(other));
                    draw_stroke_round(fb, or, card_r, 4, 0x40);
                    EpdRect badge = {or.x + or.width - 96, or.y + 12, 82, 34};
                    ui_fill_round_rect_raw(fb, badge, 17, UI_GRAY_BLACK);
                    ui_text_fixed_vc(fb, badge.x + badge.width / 2, badge.y + badge.height / 2, 20, "互换", EPD_DRAW_ALIGN_CENTER, true);
                }
            }
        }
    }
}

static void render_edit_bottom_bar(uint8_t *fb, const app_home_grid_t *grid) {
    ui_fill_rect_fast((EpdRect){0, UI_NAV_TOP, 684, 1216 - UI_NAV_TOP}, UI_GRAY_WHITE, fb);
    ui_fill_rect_fast((EpdRect){28, UI_NAV_TOP, 628, 1}, 0xC0, fb);
    if (s_edit_selected >= 0 && (unsigned)s_edit_selected < grid->count) {
        if (s_edit_moving) {
            ui_text_fixed_vc(fb, 28, 1162, 22, "点击高亮位置落位，或点同尺寸组件互换", EPD_DRAW_ALIGN_LEFT, false);
            draw_pill_btn(fb, edit_cancel_move_btn(), "取消移动", false, false);
            return;
        }
        const app_home_grid_item_t *sel = &grid->items[s_edit_selected];
        for (unsigned i = 0; i < 4u; ++i) {
            bool is_cur = (sel->w == k_edit_sizes[i][0] && sel->h == k_edit_sizes[i][1]);
            bool can = is_cur || app_home_grid_plan_resize(grid, (unsigned)s_edit_selected,
                                                           k_edit_sizes[i][0], k_edit_sizes[i][1], NULL);
            draw_pill_btn(fb, edit_size_btn(i), k_edit_size_labels[i], is_cur, !can);
        }
        draw_pill_btn(fb, edit_move_btn(), "移动", false, false);
        draw_pill_btn(fb, edit_remove_btn(), "移除", false, false);
    } else {
        ui_text_fixed_vc(fb, 342, 1162, 22, "点选组件改尺寸或移动 · 点击 + 添加组件", EPD_DRAW_ALIGN_CENTER, false);
    }
}

static void render_edit_sheet(uint8_t *fb, const app_home_grid_t *grid) {
    if (s_edit_sheet == HOME_EDIT_SHEET_NONE) return;
    EpdRect box = edit_sheet_box();
    ui_fill_round_rect_raw(fb, ui_inset_rect(box, -3), 24, UI_GRAY_WHITE);
    ui_fill_round_rect_raw(fb, box, 22, UI_GRAY_WHITE);
    draw_stroke_round(fb, box, 22, 2, UI_GRAY_BLACK);
    EpdRect close = edit_sheet_close_btn();
    int cx = close.x + close.width / 2, cy = close.y + close.height / 2;
    for (int d = -9; d <= 9; ++d) {
        epd_draw_pixel(cx + d, cy + d, UI_GRAY_BLACK, fb);
        epd_draw_pixel(cx + d, cy + d + 1, UI_GRAY_BLACK, fb);
        epd_draw_pixel(cx + d, cy - d, UI_GRAY_BLACK, fb);
        epd_draw_pixel(cx + d, cy - d + 1, UI_GRAY_BLACK, fb);
    }

    if (s_edit_sheet == HOME_EDIT_SHEET_ADD) {
        ui_text_title_bold_vc(fb, box.x + 24, box.y + 36, 26, "添加组件", NULL, EPD_DRAW_ALIGN_LEFT);
        ui_fill_rect_fast((EpdRect){box.x + 24, box.y + 66, box.width - 48, 1}, 0xD0, fb);
        unsigned shown = 0;
        for (unsigned i = 0; i < 4u; ++i) {
            app_home_widget_t w = k_edit_real_widgets[i];
            if (app_home_grid_find_widget(grid, w) >= 0) continue;
            EpdRect row = {box.x + 24, box.y + 82 + (int)shown * 86, box.width - 48, 76};
            ui_fill_round_rect_raw(fb, row, 14, 0xF5);
            ui_draw_round_rect_raw(fb, row, 14, 0x90);
            ui_text_title_bold_vc(fb, row.x + 20, row.y + 26, 24, home_widget_name(w), NULL, EPD_DRAW_ALIGN_LEFT);
            ui_text_fixed_vc(fb, row.x + 20, row.y + 54, 19, home_widget_desc(w), EPD_DRAW_ALIGN_LEFT, false);
            ui_draw_icon(fb, row.x + row.width - 28, row.y + row.height / 2, 22, UI_ICON_CHEVRON_RIGHT, UI_GRAY_BLACK);
            ++shown;
        }
        if (shown == 0) {
            ui_text_fixed_vc(fb, box.x + box.width / 2, box.y + 220, 23,
                             "全部 4 个组件均已在首页，可点击已有组件调整尺寸", EPD_DRAW_ALIGN_CENTER, false);
        }
    } else if (s_edit_sheet == HOME_EDIT_SHEET_PRESET) {
        ui_text_title_bold_vc(fb, box.x + 24, box.y + 36, 26, "推荐首页模板", NULL, EPD_DRAW_ALIGN_LEFT);
        ui_fill_rect_fast((EpdRect){box.x + 24, box.y + 66, box.width - 48, 1}, 0xD0, fb);
        for (unsigned p = 0; p < APP_HOME_PRESET_COUNT; ++p) {
            EpdRect row = {box.x + 24, box.y + 82 + (int)p * 116, box.width - 48, 104};
            ui_fill_round_rect_raw(fb, row, 16, UI_GRAY_WHITE);
            ui_draw_round_rect_raw(fb, row, 16, 0x80);
            draw_preset_mini_preview(fb, (EpdRect){row.x + 14, row.y + 10, 56, 84}, (app_home_preset_t)p);
            ui_text_title_bold_vc(fb, row.x + 88, row.y + 36, 25, k_preset_names[p], NULL, EPD_DRAW_ALIGN_LEFT);
            ui_text_fixed_vc(fb, row.x + 88, row.y + 70, 20, k_preset_descs[p], EPD_DRAW_ALIGN_LEFT, false);
        }
    }
}

static void render_root(uint8_t *fb) {
    const app_home_grid_t *grid = app_home_grid_get();
    ui_nav_status(fb);
    if (s_edit_mode) {
        render_edit_header(fb);
    } else {
        if (app_home_streak_visible()) ui_reading_streak_draw(fb, &s_streak);
        if (s_avatar_ready) ui_wallpaper_draw_avatar(fb, s_avatar, (EpdRect){588, 88, 60, 60}, 30);
        else ui_builtin_avatar_draw(fb, 588, 88, 60);
        ui_nav_draw(fb, 0);
    }
    for (unsigned i = 0; i < grid->count; ++i) {
        render_widget_item(fb, &grid->items[i]);
    }
    if (!s_edit_mode && grid->count == 0) {
        EpdRect cta = empty_home_cta_rect();
        ui_text_fixed_vc(fb, 342, 554, 24, "首页暂未放置组件", EPD_DRAW_ALIGN_CENTER, false);
        draw_pill_btn(fb, cta, "添加首页组件", false, false);
    }
    if (s_edit_mode) {
        render_edit_canvas_overlays(fb, grid);
        render_edit_bottom_bar(fb, grid);
        render_edit_sheet(fb, grid);
    } else if (ui_header_bg_active()) {
        ui_header_bg_protect_t protect = home_header_protect(true, true);
        int bg_h = home_header_bg_height();
        ui_header_bg_apply_fade(fb, (EpdRect){0, 0, UI_LOCK_WIDTH, bg_h}, &protect, bg_h, home_header_bg_fade());
    }
}

static void render(app_ctx_t *ctx, uint8_t *fb) {
    (void)ctx;
    ui_clear_page(fb);
    ui_fill_rect_fast((EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT}, 0xff, fb);
    render_root(fb);
}

static bool present(app_ctx_t *ctx, app_redraw_t redraw) {
    if (redraw == APP_REDRAW_NONE) return true;
    int64_t minute = ui_nav_clock_minute();
    if (redraw == APP_REDRAW_AREA && s_clock_pending) {
        s_clock_pending = false;
        EpdRect clock_area = {24, 18, 156, 44};
        ui_fill_rect_fast(clock_area, 0xff, ctx->fb);
        ui_nav_clock_draw(ctx->fb);
        if (!s_edit_mode && ui_header_bg_active())
            ui_header_bg_apply_fade(ctx->fb, clock_area, NULL, home_header_bg_height(), home_header_bg_fade());
        enum EpdDrawError result = display_refresh_area(ctx->hl, DISPLAY_REFRESH_DETAIL, clock_area, DISPLAY_REFRESH_DEFAULT);
        guard_draw_result(ctx->hl, result);
        if (result == EPD_DRAW_SUCCESS) s_clock_minute = minute;
        return true;
    }
    s_clock_pending = false;
    if (redraw == APP_REDRAW_AREA && s_streak_pending && !s_edit_mode && app_home_streak_visible() &&
        s_area.y == ui_reading_streak_area().y) {
        s_streak_pending = false;
        EpdRect area = ui_reading_streak_area();
        ui_fill_rect_fast(area, UI_GRAY_WHITE, ctx->fb);
        ui_reading_streak_draw(ctx->fb, &s_streak);
        if (ui_header_bg_active()) {
            ui_header_bg_protect_t protect = home_header_protect(false, true);
            ui_header_bg_apply_fade(ctx->fb, area, &protect, home_header_bg_height(), home_header_bg_fade());
        }
        enum EpdDrawError result = display_refresh_area(ctx->hl, DISPLAY_REFRESH_DETAIL, area, DISPLAY_REFRESH_DEFAULT);
        guard_draw_result(ctx->hl, result);
        s_streak_pending = result != EPD_DRAW_SUCCESS;
        return true;
    }
    bool mini_painted = false;
    if (redraw == APP_REDRAW_AREA && s_widget_dirty && !s_edit_mode) {
        const app_home_grid_t *grid = app_home_grid_get();
        for (unsigned i = 0; i < grid->count; ++i) {
            if (!(s_widget_dirty & (1u << i))) continue;
            if (grid->items[i].widget == APP_HOME_WIDGET_MINI_LIBRARY) mini_painted = true;
            render_widget_item(ctx->fb, &grid->items[i]);
        }
    } else {
        render(ctx, ctx->fb);
    }
    s_widget_dirty = 0;
#if CONFIG_READER_PERF
    const bool closing = redraw != APP_REDRAW_AREA && reader_perf_home_close_active();
    reader_perf_scope_t display_scope;
    if (closing) display_scope = reader_perf_scope_begin(READER_PERF_DISPLAY);
#endif
    enum EpdDrawError result;
    if (redraw == APP_REDRAW_AREA)
        result = display_refresh_area(ctx->hl,
            mini_painted && s_mini_motion == MINI_SETTLE ? DISPLAY_REFRESH_CLEANUP :
            mini_painted && mini_frame().motion ? DISPLAY_REFRESH_MOTION :
            s_press_pending ? DISPLAY_REFRESH_FEEDBACK : DISPLAY_REFRESH_DETAIL,
            s_area, DISPLAY_REFRESH_DEFAULT);
    else if (redraw == APP_REDRAW_FULL || s_home_force_full_once) {
        s_home_force_full_once = false;
        result = update_display_full(ctx->hl);
    } else {
        result = update_display_fast_page(ctx->hl);
    }
#if CONFIG_READER_PERF
    if (closing) reader_perf_scope_end(&display_scope);
#endif
    guard_draw_result(ctx->hl, result);
#if CONFIG_READER_PERF
    if (closing) {
        reader_perf_commit("close_home");
        reader_perf_finish(result == EPD_DRAW_SUCCESS);
    }
#endif
    if (mini_painted && result == EPD_DRAW_SUCCESS) mini_presented(ctx);
    if (redraw != APP_REDRAW_AREA && result == EPD_DRAW_SUCCESS) s_clock_minute = minute;
    if (redraw != APP_REDRAW_AREA) {
        s_streak_pending = !s_edit_mode && app_home_streak_visible() && result != EPD_DRAW_SUCCESS;
        const int64_t now = esp_timer_get_time() / 1000;
        s_background_after_ms = now + HOME_BACKGROUND_QUIET_MS;
        s_mini_after_ms = now + (result == EPD_DRAW_SUCCESS ? HOME_MINI_QUIET_MS : HOME_BACKGROUND_QUIET_MS);
    }
    return true;
}

static void refresh_excerpt(void) { book_excerpt_load(featured()->path, s_excerpt); }

static void home_sync_reading_books(void) {
    if (!app_home_has_widget(APP_HOME_WIDGET_READING)) {
        s_scan_pending = false;
        return;
    }
    const uint32_t progress_revision = book_progress_revision();
    board_sd_info_t sd = {0};
    esp_err_t error = board_sd_get_info(&sd);
    bool same = s_books_cache_valid && error != ESP_ERR_NOT_FINISHED &&
                s_cached_store_revision == book_store_revision() &&
                s_cached_sd_present == sd.present && s_cached_sd_mounted == sd.mounted &&
                !strcmp(s_cached_books_dir, app_settings_books_dir());
    char last[BOOK_STORE_PATH_MAX] = {0};
    book_progress_last_path(last, sizeof(last));
    bool changed = strcmp(last, s_cached_last_path) != 0;
    if (same && !changed) {
        if (s_cached_progress_revision != progress_revision) refresh_progress();
        s_scan_pending = false;
    } else {
        memset(&s_current, 0, sizeof(s_current));
        memset(s_recent, 0, sizeof(s_recent));
        s_scan_pending = !same;
        if (s_scan_pending) board_sd_start_probe();
        scan_books();
        if (same || error != ESP_ERR_NOT_FINISHED) remember_scan_state(&sd);
    }
    if (!same || changed) restore_cover_cache();
    s_cached_progress_revision = progress_revision;
    refresh_excerpt();
}

static void home_sync_active_widgets(void) {
    if (app_home_has_widget(APP_HOME_WIDGET_WEATHER)) {
        (void)ui_weather_prepare();
        ui_weather_sync(app_weather_view(), app_weather_now());
    } else {
        ui_weather_release_backgrounds();
    }
    if (app_home_has_widget(APP_HOME_WIDGET_MINI_LIBRARY)) {
        home_library_enter();
    }
    if (app_home_has_widget(APP_HOME_WIDGET_READING)) {
        home_sync_reading_books();
        s_cover_next = 0;
    }
}

static void edit_exit(void) {
    s_edit_mode = false;
    s_edit_selected = -1;
    s_edit_moving = false;
    s_edit_sheet = HOME_EDIT_SHEET_NONE;
}

static void on_enter(app_ctx_t *ctx) {
    s_mini_after_ms = INT64_MAX;
    s_manual_refresh_pending = false;
    s_pending_open_path[0] = 0;
    edit_exit();
    if (s_edit_open_requested) {
        s_edit_open_requested = false;
        s_edit_mode = true;
    }
    app_weather_init();
    app_home_components_init(app_weather_view()->enabled);
    (void)app_reading_journal_poll();
    s_streak_pending = false;
    if (app_home_streak_visible())
        s_streak = reading_journal_streak_view(app_reading_journal_model(), app_reading_journal_today());
    s_weather_tomorrow = false;
    s_widget_dirty = 0;
    if (app_home_has_widget(APP_HOME_WIDGET_WEATHER)) {
        (void)ui_weather_prepare();
        ui_weather_sync(app_weather_view(), app_weather_now());
    } else {
        ui_weather_release_backgrounds();
    }
    mini_cancel();
    if (app_home_has_widget(APP_HOME_WIDGET_MINI_LIBRARY)) home_library_enter();
    home_cover_generation_begin();
    (void)ctx;
    s_clock_pending = false;
    s_press_pending = false;
    s_home_force_full_once = app_settings_home_full_refresh();
    avatar_prepare_state();
    ui_header_bg_sync();
    s_cover_next = 0;
    s_cover_waiting = false;
    // 续读组件未启用时，不让它的书源和书摘读取挡住首页首帧。
    // An unused resume widget must not block the first Home frame on sources or excerpts.
    if (!app_home_has_widget(APP_HOME_WIDGET_READING)) {
        s_scan_pending = false;
        rp_boot_mark("scan");
        rp_boot_mark("excerpt");
        return;
    }
    home_sync_reading_books();
    rp_boot_mark("scan");
    rp_boot_mark("excerpt");
}

static void on_media_lost(app_ctx_t *ctx) {
    s_pending_open_path[0] = 0;
    (void)ctx;
    clear_cover_cache();
    memset(&s_current, 0, sizeof(s_current));
    memset(&s_recent, 0, sizeof(s_recent));
    mini_cancel();
    home_library_media_lost();
    s_books_cache_valid = false;
    s_excerpt[0] = 0;
    s_avatar_ready = s_avatar_pending = false;
}
static void on_media_ready(app_ctx_t *ctx) {
    (void)ctx;
    s_pending_open_path[0] = 0;
    s_books_cache_valid = false;
    s_scan_pending = app_home_has_widget(APP_HOME_WIDGET_READING);
    avatar_prepare_state();
    ui_header_bg_sync();
    if (app_home_has_widget(APP_HOME_WIDGET_WEATHER)) ui_weather_sync(app_weather_view(), app_weather_now());
    home_library_invalidate();
}
static bool home_book_work_running(void) {
    return home_library_scan_running() || book_cover_jobs_running();
}
static bool home_book_work_busy(void) {
    return app_home_has_widget(APP_HOME_WIDGET_MINI_LIBRARY) && home_book_work_running();
}
static bool open_home_book(app_ctx_t *ctx, const char *path) {
    if (!app_book_request_open_from_home(path)) return false;
    s_manual_refresh_pending = false;
    mini_cancel();
    ui_nav_request(ctx, 1);
    return true;
}
static bool request_home_book(app_ctx_t *ctx, const char *path) {
    if (s_pending_open_path[0]) return true;
    if (!path[0]) return false;
    if (!home_book_work_busy()) return open_home_book(ctx, path);
    const size_t length = strlen(path);
    if (length >= sizeof(s_pending_open_path)) return false;
    // 保存点中的书，不借用书匣；取消协作任务后由 tick 等它们归还，手势回调不等待。
    // Own the tapped path; request cooperative cancellation and let the tick drain workers without blocking input.
    memcpy(s_pending_open_path, path, length + 1);
    s_manual_refresh_pending = false;
    mini_cancel();
    home_library_pause();
    if (s_cover_generation) book_cover_jobs_cancel(s_cover_generation);
    s_cover_generation = 0;
    s_cover_next = 0;
    return true;
}
static app_redraw_t on_manual_refresh(app_ctx_t *ctx) {
    (void)ctx;
    // 目录与共用封面队列只由 UI 投递；在途任务归还后即可安全推屏，不必等整批封面。
    // Only the UI queues scans and shared cover work; refresh once in-flight work drains, not after the whole deck loads.
    if (s_pending_open_path[0]) return APP_REDRAW_NONE;
    s_manual_refresh_pending = home_book_work_busy();
    return s_manual_refresh_pending ? APP_REDRAW_NONE : APP_REDRAW_FULL;
}
static app_redraw_t on_tick(app_ctx_t *ctx) {
    if (ctx->consumed || (ctx->touch && ctx->touch->touched)) return APP_REDRAW_NONE;
    if (s_pending_open_path[0]) {
        if (home_book_work_running()) return APP_REDRAW_NONE;
        const bool opening = open_home_book(ctx, s_pending_open_path);
        s_pending_open_path[0] = 0;
        return opening ? APP_REDRAW_NONE : APP_REDRAW_PAGE;
    }
    // 挂起的全刷优先于本轮的后台投递；等待期间主循环仍处理输入与导航。
    // Drain before submitting more work; the app loop keeps handling input and navigation while waiting.
    if (s_manual_refresh_pending) return on_manual_refresh(ctx);
    // 后台书目扫描或封面任务可能读取内部 Flash（NVS / /flash），运行期间暂缓首页异步推屏与新投递，避免关缓存打断 EPD 扫描。
    // Background catalog scans and cover workers may read internal flash (NVS / /flash); defer async redraws and new jobs until they exit so cache-off reads never collide with EPD scans.
    if (home_book_work_running()) return APP_REDRAW_NONE;
    if (s_edit_mode) {
        if (ui_nav_clock_minute() != s_clock_minute) {
            s_clock_pending = true;
            s_area = (EpdRect){24, 18, 156, 44};
            return APP_REDRAW_AREA;
        }
        return APP_REDRAW_NONE;
    }
    const bool background_ready = ctx->now_ms >= s_background_after_ms &&
        ctx->now_ms - ctx->last_input_ms >= HOME_BACKGROUND_QUIET_MS;
    if (app_home_has_widget(APP_HOME_WIDGET_MINI_LIBRARY) && s_mini_motion && ctx->now_ms >= s_mini_due) {
        if (s_mini_motion != MINI_WAIT) return redraw_widgets(APP_HOME_WIDGET_MINI_LIBRARY);
        if (home_library_poll()) {
            const app_home_grid_t *g = app_home_grid_get();
            int midx = app_home_grid_find_widget(g, APP_HOME_WIDGET_MINI_LIBRARY);
            bool is_2x2 = midx >= 0 && g->items[midx].w == 2 && g->items[midx].h == 2;
            if (is_2x2) {
                s_mini_motion = MINI_OPEN;
                s_mini_step = 1;
            } else {
                mini_cancel();
            }
            return redraw_widgets(APP_HOME_WIDGET_MINI_LIBRARY);
        }
        if (ctx->request_app || home_book_work_running()) return APP_REDRAW_NONE;
    }
    bool journal_changed = app_reading_journal_poll();
    if (app_home_streak_visible()) {
        reading_streak_view_t streak = reading_journal_streak_view(app_reading_journal_model(), app_reading_journal_today());
        if (s_streak.valid != streak.valid || s_streak.days != streak.days ||
            memcmp(s_streak.dates, streak.dates, sizeof(streak.dates)) ||
            memcmp(s_streak.milliseconds, streak.milliseconds, sizeof(streak.milliseconds))) {
            s_streak = streak;
            s_streak_pending = true;
        }
    } else {
        s_streak_pending = false;
    }
    if (journal_changed) (void)redraw_widgets(APP_HOME_WIDGET_JOURNAL);
    if (s_streak_pending) {
        s_clock_pending = false;
        s_area = ui_reading_streak_area();
        return APP_REDRAW_AREA;
    }
    if (s_widget_dirty) {
        const app_home_grid_t *grid = app_home_grid_get();
        for (unsigned i = 0; i < grid->count; ++i) {
            if (s_widget_dirty & (1u << i)) s_area = home_item_rect(&grid->items[i]);
        }
        return APP_REDRAW_AREA;
    }
    if (background_ready && app_home_has_widget(APP_HOME_WIDGET_WEATHER) && app_weather_poll(true)) {
        ui_weather_sync(app_weather_view(), app_weather_now());
        app_redraw_t weather = redraw_widgets(APP_HOME_WIDGET_WEATHER);
        if (weather != APP_REDRAW_NONE) return weather;
    }
    if (app_home_has_widget(APP_HOME_WIDGET_WEATHER) && ui_weather_poll(app_weather_view(), app_weather_now())) {
        app_redraw_t weather = redraw_widgets(APP_HOME_WIDGET_WEATHER);
        if (weather != APP_REDRAW_NONE) return weather;
    }
    if (background_ready && app_home_has_widget(APP_HOME_WIDGET_WEATHER))
        ui_weather_prefetch(app_weather_view(), app_weather_now());
    if (s_scan_pending) {
        board_sd_info_t info = {0};
        if (board_sd_get_info(&info) == ESP_ERR_NOT_FINISHED) return APP_REDRAW_NONE;
        s_scan_pending = false;
        if (info.mounted) {
            home_cover_generation_begin();
            memset(&s_current, 0, sizeof(s_current));
            memset(s_recent, 0, sizeof(s_recent));
            s_cover_next = 0;
            scan_books();
            restore_cover_cache();
            remember_scan_state(&info);
            refresh_excerpt();
            avatar_prepare_state();
            return APP_REDRAW_PAGE;
        }
        remember_scan_state(&info);
    }
    if (s_avatar_pending) {
        ui_avatar_state_t state = ui_avatar_poll(s_avatar_path, 60, s_avatar);
        s_avatar_pending = state == UI_AVATAR_PENDING;
        s_avatar_ready = state == UI_AVATAR_READY;
        if (s_avatar_ready) {
            s_area = (EpdRect){588, 88, 60, 60};
            return APP_REDRAW_AREA;
        }
    }
    if (s_cover_next == 0 && app_home_has_widget(APP_HOME_WIDGET_READING)) {
        s_cover_next = 1;
        home_book_t *b = featured();
        if (b->path[0] && !b->cover) {
            int slot = b == &s_current ? 0 : (int)(b - s_recent) + 1;
            if (load_cover(b, slot)) return redraw_widgets(APP_HOME_WIDGET_READING);
            // 续读封面在途时同轮不再启动迷你书库扫描或触发其他异步推屏。
            // While the resume cover job is in flight, do not launch mini-library scans or other async redraws in the same tick.
            if (s_cover_waiting) { s_cover_next = 0; return APP_REDRAW_NONE; }
        }
    }
    const bool mini_ready = ctx->now_ms >= s_mini_after_ms && ctx->now_ms - ctx->last_input_ms >= HOME_MINI_QUIET_MS;
    if (mini_ready && app_home_has_widget(APP_HOME_WIDGET_MINI_LIBRARY) && s_mini_motion == MINI_IDLE) {
        if (!s_cover_generation || home_library_needs_generation()) home_cover_generation_begin();
        if (home_library_poll()) return redraw_widgets(APP_HOME_WIDGET_MINI_LIBRARY);
        if (ctx->request_app || home_book_work_running()) return APP_REDRAW_NONE;
    }
    if (ui_header_bg_poll()) return APP_REDRAW_PAGE;
    if (ui_nav_clock_minute() != s_clock_minute) {
        s_clock_pending = true;
        s_area = (EpdRect){24, 18, 156, 44};
        return APP_REDRAW_AREA;
    }
    return APP_REDRAW_NONE;
}

static bool hit(EpdRect r, int x, int y) { return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height; }

static EpdRect control(int x, int y) {
    if (s_edit_mode || !featured()->path[0]) return (EpdRect){0};
    const app_home_grid_t *grid = app_home_grid_get();
    int idx = app_home_grid_find_widget(grid, APP_HOME_WIDGET_READING);
    if (idx < 0) return (EpdRect){0};
    EpdRect card = home_item_rect(&grid->items[idx]);
    return hit(continue_card_hit_rect_for(card), x, y) ? card : (EpdRect){0};
}

static app_redraw_t handle_edit_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    const int x = ev->x0, y = ev->y0;
    const app_home_grid_t *grid = app_home_grid_get();

    if (s_edit_sheet != HOME_EDIT_SHEET_NONE) {
        EpdRect box = edit_sheet_box();
        if (!hit(box, x, y) || hit(edit_sheet_close_btn(), x, y)) {
            s_edit_sheet = HOME_EDIT_SHEET_NONE;
            return APP_REDRAW_PAGE;
        }
        if (s_edit_sheet == HOME_EDIT_SHEET_ADD) {
            unsigned shown = 0;
            for (unsigned i = 0; i < 4u; ++i) {
                app_home_widget_t w = k_edit_real_widgets[i];
                if (app_home_grid_find_widget(grid, w) >= 0) continue;
                EpdRect row = {box.x + 24, box.y + 82 + (int)shown * 86, box.width - 48, 76};
                if (hit(row, x, y)) {
                    if (app_home_grid_add_item(w, s_edit_add_col, s_edit_add_row, 1, 1)) {
                        home_sync_active_widgets();
                        s_edit_selected = app_home_grid_find_widget(app_home_grid_get(), w);
                    }
                    s_edit_sheet = HOME_EDIT_SHEET_NONE;
                    return APP_REDRAW_PAGE;
                }
                ++shown;
            }
        } else if (s_edit_sheet == HOME_EDIT_SHEET_PRESET) {
            for (unsigned p = 0; p < APP_HOME_PRESET_COUNT; ++p) {
                EpdRect row = {box.x + 24, box.y + 82 + (int)p * 116, box.width - 48, 104};
                if (hit(row, x, y)) {
                    if (app_home_grid_apply_preset((app_home_preset_t)p)) {
                        home_sync_active_widgets();
                        s_edit_selected = -1;
                        s_edit_moving = false;
                    }
                    s_edit_sheet = HOME_EDIT_SHEET_NONE;
                    return APP_REDRAW_PAGE;
                }
            }
        }
        return APP_REDRAW_NONE;
    }

    // 顶栏按钮 / Edit header buttons
    if (hit(edit_done_btn(), x, y)) {
        edit_exit();
        return APP_REDRAW_PAGE;
    }
    if (hit(edit_appear_btn(), x, y)) {
        edit_exit();
        app_components_open(ctx, false);
        return APP_REDRAW_NONE;
    }
    if (hit(edit_preset_btn(), x, y)) {
        s_edit_moving = false;
        s_edit_sheet = HOME_EDIT_SHEET_PRESET;
        return APP_REDRAW_PAGE;
    }

    // 底栏上下文按钮 / Contextual bottom bar
    if (y >= UI_NAV_TOP) {
        if (s_edit_selected >= 0 && (unsigned)s_edit_selected < grid->count) {
            if (s_edit_moving) {
                if (hit(edit_cancel_move_btn(), x, y)) {
                    s_edit_moving = false;
                    return APP_REDRAW_PAGE;
                }
                return APP_REDRAW_NONE;
            }
            for (unsigned i = 0; i < 4u; ++i) {
                if (hit(edit_size_btn(i), x, y)) {
                    if (app_home_grid_resize_item((unsigned)s_edit_selected,
                                                  k_edit_sizes[i][0], k_edit_sizes[i][1])) {
                        return APP_REDRAW_PAGE;
                    }
                    return APP_REDRAW_NONE;
                }
            }
            if (hit(edit_move_btn(), x, y)) {
                s_edit_moving = true;
                return APP_REDRAW_PAGE;
            }
            if (hit(edit_remove_btn(), x, y)) {
                if (app_home_grid_remove_item((unsigned)s_edit_selected)) {
                    s_edit_selected = -1;
                    s_edit_moving = false;
                    home_sync_active_widgets();
                    return APP_REDRAW_PAGE;
                }
                return APP_REDRAW_NONE;
            }
        }
        return APP_REDRAW_NONE;
    }

    // 2×4 画布点选 / 2x4 canvas interaction
    unsigned col = 0, row = 0;
    if (!ui_home_grid_hit_cell(x, y, &col, &row)) return APP_REDRAW_NONE;
    int hit_idx = app_home_grid_item_at_cell(grid, col, row);

    if (s_edit_moving && s_edit_selected >= 0 && (unsigned)s_edit_selected < grid->count) {
        if (hit_idx == s_edit_selected) {
            s_edit_moving = false;
            return APP_REDRAW_PAGE;
        }
        app_home_widget_t moved_w = grid->items[s_edit_selected].widget;
        if (app_home_grid_move_item((unsigned)s_edit_selected, col, row)) {
            s_edit_moving = false;
            s_edit_selected = app_home_grid_find_widget(app_home_grid_get(), moved_w);
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }

    if (hit_idx >= 0) {
        s_edit_selected = (s_edit_selected == hit_idx) ? -1 : hit_idx;
        return APP_REDRAW_PAGE;
    }

    // 点选空位 + ：弹出未放置组件选择 / Tap empty cell '+': open Add sheet
    s_edit_add_col = (uint8_t)col;
    s_edit_add_row = (uint8_t)row;
    s_edit_selected = -1;
    s_edit_sheet = HOME_EDIT_SHEET_ADD;
    return APP_REDRAW_PAGE;
}

static app_redraw_t on_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (s_edit_mode) return handle_edit_gesture(ctx, ev);

    if (ev->type == UI_GESTURE_PRESS) {
        s_pressed = control(ev->x0, ev->y0);
        // 只略过屏幕反馈，松手仍按相同热区开书。
        // Skip only the display feedback; tapping the same target still opens the book on release.
        s_press_pending = s_pressed.width > 0 && !s_pending_open_path[0] && !home_book_work_running();
        if (!s_press_pending) return APP_REDRAW_NONE;
        s_area = control_feedback_area(s_pressed);
        return APP_REDRAW_AREA;
    }
    bool restore = s_press_pending;
    if (ev->type == UI_GESTURE_MOVE) {
        if (s_press_pending && !hit(continue_card_hit_rect_for(s_pressed), ev->x, ev->y)) {
            s_press_pending = false;
            s_area = control_feedback_area(s_pressed);
            return APP_REDRAW_AREA;
        }
        return APP_REDRAW_NONE;
    }
    s_press_pending = false;
    if (ev->type == UI_GESTURE_LONG_PRESS &&
        hit((EpdRect){0, HOME_REGION_TOP, 684, UI_NAV_TOP - HOME_REGION_TOP}, ev->x0, ev->y0)) {
        mini_cancel();
        s_edit_mode = true;
        s_edit_moving = false;
        s_edit_sheet = HOME_EDIT_SHEET_NONE;
        unsigned col = 0, row = 0;
        s_edit_selected = ui_home_grid_hit_cell(ev->x0, ev->y0, &col, &row)
            ? app_home_grid_item_at_cell(app_home_grid_get(), col, row) : -1;
        return APP_REDRAW_PAGE;
    }
    const app_home_grid_t *grid = app_home_grid_get();
    if (ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R) {
        int midx = app_home_grid_find_widget(grid, APP_HOME_WIDGET_MINI_LIBRARY);
        if (midx >= 0 && grid->items[midx].w == 2 && grid->items[midx].h == 2 &&
            hit(home_item_rect(&grid->items[midx]), ev->x0, ev->y0)) {
            home_library_view_t v = home_library_view();
            if (v.count > 1 && s_mini_motion != MINI_CLOSE && s_mini_motion != MINI_WAIT)
                return mini_select((v.selected + v.count + (ev->type == UI_GESTURE_SWIPE_L ? 1 : -1)) % v.count);
            return APP_REDRAW_NONE;
        }
    }
    if (ev->type != UI_GESTURE_TAP) {
        if (restore) { s_area = control_feedback_area(s_pressed); return APP_REDRAW_AREA; }
        return APP_REDRAW_NONE;
    }
    int x = ev->x0, y = ev->y0;
    int tab = y >= UI_NAV_TOP ? ui_nav_hit(x, y) : -1;
    if (tab >= 0) { ui_nav_request(ctx, tab); return APP_REDRAW_NONE; }
    if (control(x, y).width) {
        home_book_t *b = featured();
        if (request_home_book(ctx, b->path)) return APP_REDRAW_NONE;
        if (restore) { s_area = control_feedback_area(s_pressed); return APP_REDRAW_AREA; }
        return APP_REDRAW_NONE;
    }
    if (hit((EpdRect){588, 88, 60, 60}, x, y)) { ui_nav_request(ctx, 3); return APP_REDRAW_NONE; }
    if (grid->count == 0 && hit(empty_home_cta_rect(), x, y)) {
        s_edit_mode = true;
        s_edit_selected = -1;
        s_edit_moving = false;
        s_edit_sheet = HOME_EDIT_SHEET_NONE;
        return APP_REDRAW_PAGE;
    }
    for (unsigned i = 0; i < grid->count; ++i) {
        const app_home_grid_item_t *it = &grid->items[i];
        EpdRect region = home_item_rect(it);
        if (!hit(region, x, y)) continue;
        if (it->widget == APP_HOME_WIDGET_MINI_LIBRARY) {
            home_library_view_t v = home_library_view();
            ui_mini_hit_t action = ui_mini_library_hit(region, &v, x, y);
            const bool is_fan = (it->w == 2 && it->h == 2);
            if (action.action == UI_MINI_RANDOM || action.action == UI_MINI_RECENT) {
                bool recent = action.action == UI_MINI_RECENT;
                if (recent == v.recent) return APP_REDRAW_NONE;
                mini_cancel();
                if (home_library_recent(recent) && is_fan) { s_mini_motion = MINI_OPEN; s_mini_step = 1; }
                return redraw_widgets(APP_HOME_WIDGET_MINI_LIBRARY);
            }
            if (s_mini_motion == MINI_CLOSE || s_mini_motion == MINI_WAIT) return APP_REDRAW_NONE;
            if (action.action == UI_MINI_SELECT) {
                if (is_fan) return mini_select(action.index);
                if (action.index < v.count && action.index != v.selected) {
                    home_library_select(action.index);
                    return redraw_widgets(APP_HOME_WIDGET_MINI_LIBRARY);
                }
                return APP_REDRAW_NONE;
            }
            if (action.action == UI_MINI_SHUFFLE) {
                if (is_fan) {
                    s_mini_motion = MINI_CLOSE;
                    s_mini_step = 1;
                } else {
                    s_mini_motion = MINI_WAIT;
                    s_mini_due = 0;
                    home_library_shuffle();
                }
                return redraw_widgets(APP_HOME_WIDGET_MINI_LIBRARY);
            }
            if (action.action == UI_MINI_OPEN && v.count) {
                unsigned open_idx = action.index < v.count ? action.index : v.selected;
                (void)request_home_book(ctx, v.books[open_idx].path);
            }
            return APP_REDRAW_NONE;
        }
        if (it->widget == APP_HOME_WIDGET_JOURNAL) {
            int picked_style = ui_reading_journal_widget_style_hit(region, x, y);
            if (picked_style >= 0) {
                (void)app_home_set_stats_style((uint8_t)picked_style);
                return redraw_widgets(APP_HOME_WIDGET_JOURNAL);
            }
            app_reading_journal_open(ctx);
            return APP_REDRAW_NONE;
        }
        if (it->widget == APP_HOME_WIDGET_WEATHER) {
            ui_weather_action_t action = ui_weather_hit(region, x, y);
            if (action == UI_WEATHER_SETTINGS) { app_components_open(ctx, false); return APP_REDRAW_NONE; }
            if (action == UI_WEATHER_CITY) { app_components_open(ctx, true); return APP_REDRAW_NONE; }
            if (action == UI_WEATHER_TODAY || action == UI_WEATHER_TOMORROW) {
                s_weather_tomorrow = action == UI_WEATHER_TOMORROW;
                ui_weather_ensure_day(app_weather_view(), app_weather_now(), s_weather_tomorrow);
                s_area = region;
                s_widget_dirty = 1u << i;
                return home_book_work_running() ? APP_REDRAW_NONE : APP_REDRAW_AREA;
            }
            if (action == UI_WEATHER_REFRESH) {
                (void)app_weather_request(APP_WEATHER_FETCH, NULL);
                return redraw_widgets(APP_HOME_WIDGET_WEATHER);
            }
        }
    }
    if (restore) { s_area = control_feedback_area(s_pressed); return APP_REDRAW_AREA; }
    return APP_REDRAW_NONE;
}

static app_back_result_t on_edge_back(app_ctx_t *ctx) {
    (void)ctx;
    if (!s_edit_mode) return (app_back_result_t){.redraw = APP_REDRAW_NONE, .accepted = false};
    if (s_edit_sheet != HOME_EDIT_SHEET_NONE) {
        s_edit_sheet = HOME_EDIT_SHEET_NONE;
        return (app_back_result_t){.redraw = APP_REDRAW_PAGE, .accepted = true};
    }
    if (s_edit_moving) {
        s_edit_moving = false;
        return (app_back_result_t){.redraw = APP_REDRAW_PAGE, .accepted = true};
    }
    edit_exit();
    return (app_back_result_t){.redraw = APP_REDRAW_PAGE, .accepted = true};
}

static app_redraw_t on_key(app_ctx_t *ctx, int key) {
    if (!s_edit_mode) return APP_REDRAW_NONE;
    if (key == UI_KEY_1 || key == UI_KEY_2 || key == UI_KEY_3) {
        return on_edge_back(ctx).redraw;
    }
    return APP_REDRAW_NONE;
}

static bool no_menu_handle(app_ctx_t *ctx) { (void)ctx; return false; }

static app_horizontal_zone_t horizontal_zone(app_ctx_t *ctx, int x, int y) {
    (void)ctx;
    if (s_edit_mode) return APP_HORIZONTAL_BLOCK;
    const app_home_grid_t *grid = app_home_grid_get();
    for (unsigned i = 0; i < grid->count; ++i) {
        const app_home_grid_item_t *it = &grid->items[i];
        EpdRect region = home_item_rect(it);
        if (it->widget == APP_HOME_WIDGET_READING && featured()->path[0] &&
            hit(reading_cover_rect_for(region), x, y))
            return APP_HORIZONTAL_LOCAL;
        if (it->widget == APP_HOME_WIDGET_MINI_LIBRARY && it->w == 2 && it->h == 2) {
            home_library_view_t view = home_library_view();
            ui_mini_action_t act = ui_mini_library_hit(region, &view, x, y).action;
            if (act == UI_MINI_SELECT || act == UI_MINI_OPEN) return APP_HORIZONTAL_LOCAL;
        }
    }
    return APP_HORIZONTAL_DEFAULT;
}

static bool main_page_visible(app_ctx_t *ctx) { (void)ctx; return !s_edit_mode; }
static display_rect_t area_hint(app_ctx_t *ctx) { (void)ctx; return display_rect_from_epd(s_area); }

static void home_before_lock(app_ctx_t *ctx) {
    (void)ctx;
    edit_exit();
    s_manual_refresh_pending = false;
    s_pending_open_path[0] = 0;
    mini_cancel();
    home_library_pause();
    app_weather_cancel();
    (void)app_reading_journal_flush();
}
static void home_exit(app_ctx_t *ctx) {
    home_before_lock(ctx);
    home_library_leave();
    // 离页前限时等待已取消的后台任务退出当前 Flash/NVS 读取，避免撞上切页扫描。
    // Briefly drain cancelled background workers before exit so residual flash/NVS reads never collide with the transition scan.
    (void)home_library_quiesce(250);
    ui_weather_release();
    book_cover_jobs_cancel(s_cover_generation);
    (void)book_cover_jobs_quiesce(250);
    s_cover_generation = 0;
    s_cover_waiting = false;
}
const app_desc_t app_dashboard = {
    .title = "首页 Home", .detail = "继续阅读", .enter_full = false, .owns_keys = true, .menu_handle_enabled = no_menu_handle,
    .horizontal_zone = horizontal_zone, .main_page_visible = main_page_visible,
    .on_enter = on_enter, .on_exit = home_exit, .on_before_lock=home_before_lock,
    .on_media_lost = on_media_lost, .on_media_ready = on_media_ready,
    .render = render, .present = present, .on_manual_refresh = on_manual_refresh,
    .on_tick = on_tick, .on_gesture = on_gesture, .on_key = on_key, .edge_back = on_edge_back, .area_hint = area_hint,
};
