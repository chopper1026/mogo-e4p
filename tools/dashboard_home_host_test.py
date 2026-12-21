#!/usr/bin/env python3
"""中文：首页 2×4 Bento 网格、多尺寸局部刷新、后台协同交还与 1:1 所见即所得编辑态回归。
English: Regress Home 2x4 Bento grid, multi-size isolated partial updates, worker quiesce and 1:1 inline edit mode.
"""
from pathlib import Path
import os
import subprocess
import tempfile

from home_cover_cache_host_test import function
from run_reader_baseline import toolchain
from home_library_test_support import doubles, ui_doubles

ROOT = Path(__file__).resolve().parents[1]
HOME = Path(os.environ.get("HOME_TEST_SOURCE", ROOT / "main/apps/app_dashboard.c"))
source = HOME.read_text()
for retired in ("HOME_COMPONENT", "HOME_GOAL", "HOME_TIME", "ui_home_clock",
                "ui_home_folder", "book_ticket", "home_goal_minutes"):
    assert retired not in source, f"retired Home implementation remains: {retired}"

unit = r'''
#include <assert.h>
#include "''' + str(ROOT / 'main/image/image_decode.h') + r'''"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ui_image_dither.h"
#define UI_LOCK_WIDTH 684
#define UI_LOCK_HEIGHT 1216
#define BOOK_EXCERPT_CAP 128
#define UI_GRAY_WHITE 255
#define UI_GRAY_BLACK 0
#define UI_GRAY_LIGHT 144
#define UI_KEY_1 0
#define UI_KEY_2 1
#define UI_KEY_3 2
#define WEATHER_REGION_WIDTH 684
#define WEATHER_REGION_HEIGHT 472
#define ESP_OK 0
#define ESP_ERR_NOT_FINISHED 7
#define DISPLAY_REFRESH_DEFAULT 0
enum EpdDrawError {EPD_DRAW_SUCCESS, EPD_DRAW_FAILED};
enum {DISPLAY_REFRESH_DETAIL, DISPLAY_REFRESH_FEEDBACK, DISPLAY_REFRESH_MOTION, DISPLAY_REFRESH_SETTLE, DISPLAY_REFRESH_CLEANUP};
enum EpdFontFlags {EPD_DRAW_ALIGN_LEFT, EPD_DRAW_ALIGN_CENTER, EPD_DRAW_ALIGN_RIGHT};
typedef enum {APP_REDRAW_NONE, APP_REDRAW_AREA, APP_REDRAW_PAGE, APP_REDRAW_FULL} app_redraw_t;
typedef struct {app_redraw_t redraw; bool accepted;} app_back_result_t;
typedef struct {int x,y,width,height;} EpdRect;
typedef struct {bool touched;} touch_t;
typedef struct {bool consumed;touch_t *touch;uint8_t *fb;void *hl;int64_t now_ms,last_input_ms;const void *request_app;} app_ctx_t;
enum {UI_GESTURE_PRESS, UI_GESTURE_MOVE, UI_GESTURE_TAP, UI_GESTURE_LONG_PRESS,
      UI_GESTURE_SWIPE_L, UI_GESTURE_SWIPE_R, UI_GESTURE_SWIPE_U, UI_GESTURE_CANCEL};
typedef struct {int type,x0,y0,x,y;} ui_gesture_event_t;
typedef struct {char path[128],title[128],author[128];uint8_t *cover;
    bool cover_fast;uint16_t cover_width,cover_height;
    bool has_progress;struct {unsigned pct;} progress;} home_book_t;
typedef struct {bool mounted;} board_sd_info_t;
typedef enum {UI_AVATAR_PENDING, UI_AVATAR_READY, UI_AVATAR_FAILED} ui_avatar_state_t;
typedef enum {APP_HORIZONTAL_DEFAULT, APP_HORIZONTAL_LOCAL, APP_HORIZONTAL_TABS, APP_HORIZONTAL_BLOCK} app_horizontal_zone_t;
typedef int app_desc_t;
static const app_desc_t app_dashboard = 1;
#include "ui_home_grid.h"
#define HOME_REGION_TOP UI_HOME_GRID_TOP
#define HOME_REGION_HEIGHT ((UI_NAV_TOP - HOME_REGION_TOP) / 2)
#define HOME_BACKGROUND_QUIET_MS 1500
#define HOME_MINI_QUIET_MS 180

// Transactional in-memory NVS stub for real home_components.c
typedef int nvs_handle_t;
typedef int esp_err_t;
#define NVS_READONLY 0
#define NVS_READWRITE 1
static uint8_t nvs_regions;
static bool nvs_has_regions, nvs_has_grid;
static char nvs_grid[32];
static uint8_t nvs_pending_regions;
static char nvs_pending_grid[32];
static bool nvs_staged_regions, nvs_staged_grid;
bool epd_flash_begin(void){return true;}
void epd_flash_end(void){}
esp_err_t nvs_open(const char *ns,int m,nvs_handle_t *h){(void)ns;(void)m;*h=1;nvs_staged_regions=nvs_staged_grid=false;return ESP_OK;}
esp_err_t nvs_get_u8(nvs_handle_t h,const char *k,uint8_t *v){(void)h;if(!strcmp(k,"home_regions")&&nvs_has_regions){*v=nvs_regions;return ESP_OK;}return 1;}
esp_err_t nvs_get_str(nvs_handle_t h,const char *k,char *o,size_t *l){(void)h;if(!strcmp(k,"home_grid")&&nvs_has_grid){size_t n=strlen(nvs_grid)+1;if(*l>=n){memcpy(o,nvs_grid,n);*l=n;return ESP_OK;}}return 1;}
esp_err_t nvs_set_u8(nvs_handle_t h,const char *k,uint8_t v){(void)h;if(!strcmp(k,"home_regions")){nvs_pending_regions=v;nvs_staged_regions=true;}return ESP_OK;}
esp_err_t nvs_set_str(nvs_handle_t h,const char *k,const char *v){(void)h;if(!strcmp(k,"home_grid")){strncpy(nvs_pending_grid,v,sizeof(nvs_pending_grid)-1);nvs_pending_grid[sizeof(nvs_pending_grid)-1]=0;nvs_staged_grid=true;}return ESP_OK;}
esp_err_t nvs_commit(nvs_handle_t h){(void)h;if(nvs_staged_regions){nvs_regions=nvs_pending_regions;nvs_has_regions=true;}if(nvs_staged_grid){strcpy(nvs_grid,nvs_pending_grid);nvs_has_grid=true;}return ESP_OK;}
void nvs_close(nvs_handle_t h){(void)h;}
'''
unit += '\n#include "' + str(ROOT / 'main/settings/home_components.c') + '"\n'
unit += r'''
#include "reading_journal_model.h"
static home_book_t s_current, s_recent[6];
static bool s_clock_pending, s_press_pending, s_home_force_full_once, s_scan_pending;
static bool s_manual_refresh_pending, scan_running, cover_running, s_books_cache_valid;
static bool s_edit_mode, s_edit_open_requested, s_edit_moving;
static int s_edit_selected = -1;
typedef enum { HOME_EDIT_SHEET_NONE = 0, HOME_EDIT_SHEET_ADD, HOME_EDIT_SHEET_PRESET } home_edit_sheet_t;
static home_edit_sheet_t s_edit_sheet;
static uint8_t s_edit_add_col, s_edit_add_row;
static char s_pending_open_path[288], requested_open_path[288];
static unsigned scan_pauses, cover_cancels, scan_quiesces, cover_quiesces;
bool home_library_scan_running(void){return scan_running;}
bool book_cover_jobs_running(void){return cover_running;}
void home_library_enter(void){}
void home_library_pause(void){++scan_pauses;}
void home_library_leave(void){}
bool home_library_quiesce(unsigned timeout_ms){assert(timeout_ms==250);++scan_quiesces;return true;}
void home_library_media_lost(void){}
void home_library_invalidate(void){}
static bool app_reading_journal_flush(void){return true;}
static bool s_streak_pending, s_avatar_pending, s_avatar_ready, s_cover_waiting;
static char s_avatar_path[288], s_excerpt[128];
static uint8_t s_avatar[3600];
static EpdRect s_pressed, s_area, last_area;
static int64_t s_clock_minute = -2, minute;
static int64_t s_background_after_ms, s_mini_after_ms;
static int64_t esp_timer_get_time(void){return 0;}
static unsigned s_cover_generation;
static int s_cover_next, cover_calls, scan_calls, nav = -1, open_calls, library_calls, weather_requests;
static bool library_city, s_weather_tomorrow;
static unsigned s_widget_dirty;
static reading_streak_view_t s_streak, streak_view;
static int streak_queries;
reading_streak_view_t reading_journal_streak_view(const reading_journal_model_t *model,const reading_journal_date_t *today){
    (void)model;(void)today;++streak_queries;return streak_view;
}
static const reading_journal_model_t *app_reading_journal_model(void){return NULL;}
static const reading_journal_date_t *app_reading_journal_today(void){return NULL;}
static const char *app_reading_journal_notice(void){return "";}
static bool journal_changed;
static int journal_opens;
static bool app_reading_journal_poll(void){bool changed=journal_changed;journal_changed=false;return changed;}
static void app_reading_journal_open(app_ctx_t *ctx){(void)ctx;++journal_opens;}
static int ui_reading_journal_widget_style_hit(EpdRect region,int x,int y){
    if(ui_home_card_size_for_rect(region)!=UI_HOME_SIZE_2X2)return -1;
    EpdRect pill={region.x+region.width-248,region.y+12,198,48};
    if(x>=pill.x&&x<pill.x+pill.width&&y>=pill.y&&y<pill.y+pill.height)return (x-pill.x)*3/pill.width;
    return -1;
}
static int draws, pages, fulls, last_intent, clock_paints, weather_paints;
static bool wait_cover, fail_open;
static int contrast = 100;
static int app_settings_system_contrast(void){return contrast;}
static inline uint8_t ui_control_gray(uint8_t gray);
static enum EpdDrawError draw_result;
static uint8_t framebuffer[UI_LOCK_WIDTH * UI_LOCK_HEIGHT];
static void pixel(uint8_t *fb,int x,int y,uint8_t gray){
    assert(x>=0&&x<UI_LOCK_WIDTH&&y>=0&&y<UI_LOCK_HEIGHT);
    fb[y*UI_LOCK_WIDTH+x]=gray;
}
static void ui_fill_rect_fast(EpdRect r,uint8_t gray,uint8_t *fb){
    for(int y=r.y;y<r.y+r.height;++y)for(int x=r.x;x<r.x+r.width;++x)pixel(fb,x,y,gray);
}
static void ui_clear_page(uint8_t *fb){memset(fb,255,sizeof(framebuffer));}
static void ui_reading_journal_widget(uint8_t *fb,EpdRect region,const reading_journal_model_t *model,const reading_journal_date_t *today,reading_stats_style_t style,const char *notice){
    (void)model;(void)today;(void)style;(void)notice;ui_fill_rect_fast(region,0x77,fb);
}
static void epd_draw_pixel(int x,int y,uint8_t gray,uint8_t *fb){pixel(fb,x,y,gray);}
static void ui_draw_round_rect(uint8_t *fb,EpdRect r,int radius,uint8_t gray){
    (void)radius;gray=ui_control_gray(gray);
    for(int x=r.x;x<r.x+r.width;++x){pixel(fb,x,r.y,gray);pixel(fb,x,r.y+r.height-1,gray);}
    for(int y=r.y;y<r.y+r.height;++y){pixel(fb,r.x,y,gray);pixel(fb,r.x+r.width-1,y,gray);}
}
static void ui_draw_round_rect_raw(uint8_t *fb,EpdRect r,int radius,uint8_t gray){
    (void)radius;
    for(int x=r.x;x<r.x+r.width;++x){pixel(fb,x,r.y,gray);pixel(fb,x,r.y+r.height-1,gray);}
    for(int y=r.y;y<r.y+r.height;++y){pixel(fb,r.x,y,gray);pixel(fb,r.x+r.width-1,y,gray);}
}
static void ui_fill_round_rect_raw(uint8_t *fb,EpdRect r,int radius,uint8_t gray){(void)radius;ui_fill_rect_fast(r,gray,fb);}
#include "ui_home_card.h"
static void ui_text_fixed_vc(uint8_t *fb,int x,int y,int px,const char *t,enum EpdFontFlags a,bool inv){(void)fb;(void)x;(void)y;(void)px;(void)t;(void)a;(void)inv;}
static void ui_text_fixed_ink_vc(uint8_t *fb,int x,int y,int px,const char *t,enum EpdFontFlags a,uint8_t g){(void)fb;(void)x;(void)y;(void)px;(void)t;(void)a;(void)g;}
static void ui_text_title_bold_vc(uint8_t *fb,int x,int y,int px,const char *t,const char *s,enum EpdFontFlags a){(void)fb;(void)x;(void)y;(void)px;(void)t;(void)s;(void)a;}
static void ui_text_title_ink_vc(uint8_t *fb,int x,int y,int px,const char *t,const char *s,enum EpdFontFlags a,uint8_t ink,uint8_t bg){(void)fb;(void)x;(void)y;(void)px;(void)t;(void)s;(void)a;(void)ink;(void)bg;}
static int ui_text_fixed_width_px(int px,const char *t){return px*(int)strlen(t)/2;}
static void label(uint8_t *fb,int x,int y,int px,const char *t,enum EpdFontFlags a,uint8_t g){(void)fb;(void)x;(void)y;(void)px;(void)t;(void)a;(void)g;}
static void label_on(uint8_t *fb,int x,int y,int px,const char *t,enum EpdFontFlags a,uint8_t g,uint8_t bg){(void)fb;(void)x;(void)y;(void)px;(void)t;(void)a;(void)g;(void)bg;}
static void fit(char *t,int px,int w){(void)t;(void)px;(void)w;}
static int title_lines(uint8_t *fb,int top,const char *t,uint8_t bg){(void)fb;(void)top;(void)t;(void)bg;return 1;}
enum {UI_ICON_CHEVRON_RIGHT, UI_ICON_SLIDERS_HORIZONTAL};
static void ui_draw_icon(uint8_t *fb,int x,int y,int px,int icon,uint8_t gray){(void)px;(void)icon;pixel(fb,x,y,gray);}
static void ui_nav_status(uint8_t *fb){(void)fb;}
static void ui_nav_draw(uint8_t *fb,int active){(void)fb;(void)active;}
static int64_t ui_nav_clock_minute(void){return minute;}
static void ui_nav_clock_draw(uint8_t *fb){++clock_paints;ui_fill_rect_fast((EpdRect){24,18,156,44},0x11,fb);}
static int ui_nav_hit(int x,int y){(void)x;return y>=UI_NAV_TOP?2:-1;}
static void ui_nav_request(app_ctx_t *ctx,int tab){(void)ctx;nav=tab;}
static void ui_wallpaper_draw_avatar(uint8_t *fb,const uint8_t *src,EpdRect r,int rad){(void)src;(void)rad;ui_fill_rect_fast(r,0x33,fb);}
static void ui_builtin_avatar_draw(uint8_t *fb,int x,int y,int size){ui_fill_rect_fast((EpdRect){x,y,size,size},0x44,fb);}
static ui_avatar_state_t ui_avatar_poll(const char *p,int s,uint8_t *o){(void)p;(void)s;(void)o;return UI_AVATAR_FAILED;}
static void avatar_prepare_state(void){}
static void clear_cover_cache(void){}
static void scan_books(void){++scan_calls;}
static void restore_cover_cache(void){}
static void remember_scan_state(const board_sd_info_t *info){(void)info;}
static void refresh_excerpt(void){}
static void home_sync_reading_books(void){++scan_calls;}
static bool load_cover(home_book_t *b,int slot){(void)b;(void)slot;++cover_calls;s_cover_waiting=wait_cover;return !wait_cover;}
static home_book_t *featured(void){return s_current.path[0]?&s_current:&s_recent[0];}
static int board_sd_get_info(board_sd_info_t *info){info->mounted=true;return 0;}
static enum EpdDrawError display_refresh_area(void *hl,int intent,EpdRect area,int mode){(void)hl;(void)mode;++draws;last_intent=intent;last_area=area;return draw_result;}
static enum EpdDrawError update_display_full(void *hl){(void)hl;++fulls;return draw_result;}
static enum EpdDrawError update_display_fast_page(void *hl){(void)hl;++pages;return draw_result;}
static void guard_draw_result(void *hl,enum EpdDrawError r){(void)hl;(void)r;}
static bool app_book_request_open_from_home(const char *path){strcpy(requested_open_path,path);++open_calls;return !fail_open;}
static unsigned book_cover_jobs_begin(void){return ++s_cover_generation;}
static void book_cover_jobs_cancel(unsigned g){(void)g;++cover_cancels;}
static bool book_cover_jobs_quiesce(unsigned t){assert(t==250);++cover_quiesces;return true;}
static EpdRect ui_reading_streak_area(void){return (EpdRect){36,78,520,76};}
static void ui_reading_streak_draw(uint8_t *fb,const reading_streak_view_t *v){(void)v;ui_fill_rect_fast(ui_reading_streak_area(),0x88,fb);}
static void ui_weather_release(void){}
static bool ui_weather_prepare(void){return true;}
static void ui_weather_release_backgrounds(void){}
#include "weather_service.h"
static app_weather_view_t weather_view;
static const app_weather_view_t *app_weather_view_stub(void){return &weather_view;}
#define app_weather_view app_weather_view_stub
static int64_t app_weather_now_stub(void){return 1793579400;}
#define app_weather_now app_weather_now_stub
static bool poll_changed;
void app_weather_cancel(void){}
static bool app_weather_poll_stub(bool automatic){assert(automatic==app_home_has_widget(APP_HOME_WIDGET_WEATHER));return poll_changed;}
#define app_weather_poll app_weather_poll_stub
static void app_components_open(app_ctx_t *ctx,bool city){(void)ctx;library_city=city;++library_calls;}
static void ui_weather_sync(const app_weather_view_t *v,int64_t now){(void)v;(void)now;}
static void ui_weather_ensure_day(const app_weather_view_t *v,int64_t now,bool tomorrow){(void)v;(void)now;(void)tomorrow;}
static void ui_weather_prefetch(const app_weather_view_t *v,int64_t now){(void)v;(void)now;}
static bool ui_weather_poll(const app_weather_view_t *v,int64_t now){(void)v;(void)now;return false;}
static void ui_weather_draw(uint8_t *f,EpdRect region,bool tomorrow,const app_weather_view_t *v,int64_t now){
    (void)v;assert(now==1793579400);++weather_paints;
    ui_fill_rect_fast(region,tomorrow?0x66:0x55,f);
}
typedef enum {UI_WEATHER_NONE,UI_WEATHER_CITY,UI_WEATHER_TODAY,UI_WEATHER_TOMORROW,UI_WEATHER_REFRESH,UI_WEATHER_SETTINGS} ui_weather_action_t;
static int epd_rotated_display_width(void){return 684;}
static int epd_rotated_display_height(void){return 1216;}
static bool app_weather_request_stub(app_weather_request_t request,const char *query){(void)query;assert(request==APP_WEATHER_FETCH);++weather_requests;return true;}
#define app_weather_request app_weather_request_stub
#define UI_HEADER_BG_ACTIVE_HEIGHT 200
#define UI_HEADER_BG_FADE_HOME_PX 80
typedef struct {bool has_circle;int circle_cx,circle_cy,circle_r;unsigned rect_count;EpdRect rects[8];} ui_header_bg_protect_t;
static bool header_bg_active_flag,header_bg_poll_flag;
static int header_bg_apply_calls;
static bool ui_header_bg_active(void){return header_bg_active_flag;}
static bool ui_header_bg_poll(void){bool v=header_bg_poll_flag;header_bg_poll_flag=false;return v;}
static void ui_header_bg_apply_fade(uint8_t *fb,EpdRect area,const ui_header_bg_protect_t *protect,int bottom_y,int fade_px){(void)fb;(void)area;(void)protect;(void)bottom_y;(void)fade_px;++header_bg_apply_calls;}
static void ui_header_bg_sync(void){}
static unsigned ui_reading_streak_spine_rects(const reading_streak_view_t *view,EpdRect rects[READING_STREAK_DAYS]){(void)view;memset(rects,0,sizeof(EpdRect)*READING_STREAK_DAYS);return READING_STREAK_DAYS;}
'''
for wfn in ("is_bento_card_size", "valid_region", "is_legacy_full_region", "bento_refresh_button", "bento_tabs_rect", "refresh_button", "ui_weather_hit"):
    unit += "\n" + function(wfn, ROOT / "main/ui/ui_weather.c")
unit += "\n" + function("ui_control_gray", ROOT / "main/ui/ui_kit.h")
unit += "\n" + function("ui_contrast_gray", ROOT / "main/ui/ui_kit.c")
unit += "\n" + function("ui_inset_rect", ROOT / "main/ui/ui_kit.c")
unit += doubles() + ui_doubles()
unit += r'''
static const app_home_widget_t k_edit_real_widgets[4]={APP_HOME_WIDGET_READING,APP_HOME_WIDGET_MINI_LIBRARY,APP_HOME_WIDGET_WEATHER,APP_HOME_WIDGET_JOURNAL};
static const uint8_t k_edit_sizes[4][2]={{1,1},{2,1},{1,2},{2,2}};
static const char *const k_edit_size_labels[4]={"1×1","2×1","1×2","2×2"};
static const char *const k_preset_names[APP_HOME_PRESET_COUNT]={"全能四件套","错落四件套","双栏四件套","经典双大卡"};
static const char *const k_preset_descs[APP_HOME_PRESET_COUNT]={"a","b","c","d"};
'''
for name in (
    "home_cover_generation_begin", "mini_frame", "mini_cancel", "home_region", "home_item_rect",
    "reading_cover_rect_for", "continue_card_hit_rect_for", "continue_card_pressed_rect",
    "control_feedback_area", "home_frame", "draw_cover_mode", "draw_cover",
    "reading_closing_punct", "reading_wrap_text_widths", "reading_draw_solid_cta",
    "render_reading_bento", "render_widget_item", "home_book_work_running", "home_book_work_busy",
    "redraw_widgets", "mini_select", "mini_presented", "home_header_protect",
    "app_dashboard_open_edit", "home_header_bg_height", "home_header_bg_fade",
    "edit_preset_btn", "edit_appear_btn", "edit_done_btn", "edit_size_btn",
    "edit_move_btn", "edit_remove_btn", "edit_cancel_move_btn", "empty_home_cta_rect",
    "edit_sheet_box", "edit_sheet_close_btn", "home_widget_name", "home_widget_desc",
    "draw_stroke_round", "draw_pill_btn", "draw_preset_mini_preview",
    "render_edit_header", "render_edit_canvas_overlays", "render_edit_bottom_bar", "render_edit_sheet",
    "render_root", "render", "present", "home_sync_active_widgets", "edit_exit",
    "open_home_book", "request_home_book", "on_manual_refresh", "on_tick",
    "home_before_lock", "home_exit", "on_media_lost", "on_media_ready",
    "hit", "control", "handle_edit_gesture", "on_gesture", "on_edge_back", "on_key",
    "horizontal_zone", "main_page_visible"
):
    unit += "\n" + function(name, HOME)

unit += r'''
static uint8_t before[sizeof(framebuffer)];
static void isolated(EpdRect area){
    for(int y=0;y<1216;++y)for(int x=0;x<684;++x)
        if(x<area.x||x>=area.x+area.width||y<area.y||y>=area.y+area.height)
            assert(framebuffer[y*684+x]==before[y*684+x]);
}
static ui_gesture_event_t tap_at(EpdRect r){
    int cx=r.x+r.width/2, cy=r.y+r.height/2;
    return (ui_gesture_event_t){UI_GESTURE_TAP,cx,cy,cx,cy};
}
int main(void){
    app_ctx_t ctx={.fb=framebuffer,.now_ms=2000};
    strcpy(s_current.path,"/sdcard/books/a.epub");
    strcpy(s_current.title,"瓦尔登湖");

    // 1. All 4 Bento presets render cleanly & isolated partial updates touch only the dirty card
    for(unsigned p=0;p<APP_HOME_PRESET_COUNT;++p){
        assert(app_home_grid_apply_preset((app_home_preset_t)p));
        render(&ctx,framebuffer);
    }
    assert(app_home_grid_apply_preset(APP_HOME_PRESET_ALL_IN_ONE));
    render(&ctx,framebuffer);
    // Weather (2x1 at row 2) today/tomorrow toggle updates only Weather card rect
    EpdRect wrect=ui_home_grid_rect(0,2,2,1);
    EpdRect wtabs=bento_tabs_rect(wrect);
    memcpy(before,framebuffer,sizeof(before));
    ui_gesture_event_t ev={UI_GESTURE_TAP,wtabs.x+wtabs.width-10,wtabs.y+wtabs.height/2,wtabs.x+wtabs.width-10,wtabs.y+wtabs.height/2};
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_AREA&&s_weather_tomorrow);
    assert(present(&ctx,APP_REDRAW_AREA));
    isolated(wrect);

    // 2. Journal 1x1 tap opens Reading Journal; 2x2 style pill switches style
    EpdRect jrect=ui_home_grid_rect(0,3,1,1);
    int j_before=journal_opens;
    ev=tap_at(jrect);
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_NONE&&journal_opens==j_before+1);

    // 3. Long press enters 1:1 WYSIWYG Home Edit Mode and selects the pressed widget
    assert(main_page_visible(&ctx));
    ev=(ui_gesture_event_t){UI_GESTURE_LONG_PRESS,jrect.x+30,jrect.y+30,jrect.x+30,jrect.y+30};
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_PAGE&&s_edit_mode&&!main_page_visible(&ctx));
    assert(horizontal_zone(&ctx,340,500)==APP_HORIZONTAL_BLOCK);
    assert(s_edit_selected==app_home_grid_find_widget(app_home_grid_get(),APP_HOME_WIDGET_JOURNAL));
    render(&ctx,framebuffer);

    // 4. Edit Mode: move + same-size swap (Journal 1x1 <-> Mini Library 1x1)
    ev=tap_at(edit_move_btn());
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_PAGE&&s_edit_moving);
    EpdRect mrect=ui_home_grid_rect(1,3,1,1);
    ev=tap_at(mrect);
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_PAGE&&!s_edit_moving);
    const app_home_grid_t *g=app_home_grid_get();
    int jidx=app_home_grid_find_widget(g,APP_HOME_WIDGET_JOURNAL);
    int midx=app_home_grid_find_widget(g,APP_HOME_WIDGET_MINI_LIBRARY);
    assert(g->items[jidx].col==1&&g->items[jidx].row==3);
    assert(g->items[midx].col==0&&g->items[midx].row==3);

    // 5. Remove Mini Library -> empty cell (0,3) -> resize Journal (1,3) from 1x1 to 2x1 nudges left to (0,3)!
    ev=tap_at(ui_home_grid_rect(0,3,1,1)); // select Mini Library
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_PAGE);
    ev=tap_at(edit_remove_btn());
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_PAGE&&!app_home_has_widget(APP_HOME_WIDGET_MINI_LIBRARY));
    ev=tap_at(ui_home_grid_rect(1,3,1,1)); // select Journal
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_PAGE);
    ev=tap_at(edit_size_btn(1)); // 2x1
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_PAGE);
    g=app_home_grid_get();
    jidx=app_home_grid_find_widget(g,APP_HOME_WIDGET_JOURNAL);
    assert(g->items[jidx].col==0&&g->items[jidx].row==3&&g->items[jidx].w==2&&g->items[jidx].h==1);

    // 6. Remove Journal -> tap empty '+' cell -> add Mini Library back via Add sheet
    ev=tap_at(edit_remove_btn());
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_PAGE&&!app_home_has_widget(APP_HOME_WIDGET_JOURNAL));
    ev=tap_at(ui_home_grid_rect(0,3,1,1));
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_PAGE&&s_edit_sheet==HOME_EDIT_SHEET_ADD);
    render(&ctx,framebuffer);
    EpdRect sheet=edit_sheet_box();
    // First unplaced row in k_edit_real_widgets order is MINI_LIBRARY
    ev=tap_at((EpdRect){sheet.x+24,sheet.y+82,sheet.width-48,76});
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_PAGE&&s_edit_sheet==HOME_EDIT_SHEET_NONE);
    assert(app_home_has_widget(APP_HOME_WIDGET_MINI_LIBRARY));

    // 7. Preset sheet: switch to Dual Column preset instantaneously
    ev=tap_at(edit_preset_btn());
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_PAGE&&s_edit_sheet==HOME_EDIT_SHEET_PRESET);
    render(&ctx,framebuffer);
    sheet=edit_sheet_box();
    ev=tap_at((EpdRect){sheet.x+24,sheet.y+82+2*116,sheet.width-48,104}); // APP_HOME_PRESET_DUAL_COL
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_PAGE&&s_edit_sheet==HOME_EDIT_SHEET_NONE);
    assert(app_home_grid_get()->items[0].w==1&&app_home_grid_get()->items[0].h==2);

    // 8. edge_back / Done / Appearance entry exits edit mode cleanly
    app_back_result_t eb=on_edge_back(&ctx);
    assert(eb.accepted&&eb.redraw==APP_REDRAW_PAGE&&!s_edit_mode&&main_page_visible(&ctx));
    app_dashboard_open_edit(&ctx);
    assert(s_edit_open_requested&&ctx.request_app==&app_dashboard);
    s_edit_mode=true;
    int lib_before=library_calls;
    ev=tap_at(edit_appear_btn());
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_NONE&&!s_edit_mode&&library_calls==lib_before+1&&!library_city);

    // 9. Empty Home renders clean prompt & tapping CTA opens Edit Mode
    app_home_grid_t empty_g={0};
    assert(app_home_grid_save(&empty_g));
    render(&ctx,framebuffer);
    ev=tap_at(empty_home_cta_rect());
    assert(on_gesture(&ctx,&ev)==APP_REDRAW_PAGE&&s_edit_mode);
    home_exit(&ctx);
    assert(!s_edit_mode&&scan_quiesces>=1&&cover_quiesces>=1);

    // 10. Card border chrome: Soft draws 0x90 stroke, Paper draws 0x20 stroke + shadow, Borderless paints zero border/shadow pixels
    {
        EpdRect slot = ui_home_grid_rect(0, 0, 1, 1);
        assert(app_home_set_card_style(APP_HOME_CARD_STYLE_SOFT));
        EpdRect sf = ui_home_card_begin(framebuffer, slot);
        ui_home_card_end(framebuffer, slot);
        assert(sf.width == slot.width && sf.height == slot.height);
        assert(framebuffer[slot.y * UI_LOCK_WIDTH + slot.x + slot.width / 2] == UI_HOME_CARD_BORDER_SOFT);

        assert(app_home_set_card_style(APP_HOME_CARD_STYLE_PAPER));
        EpdRect pf = ui_home_card_begin(framebuffer, slot);
        ui_home_card_end(framebuffer, slot);
        assert(pf.width == slot.width - UI_HOME_CARD_SHADOW_PAPER);
        assert(framebuffer[slot.y * UI_LOCK_WIDTH + slot.x + pf.width / 2] == UI_HOME_CARD_BORDER_PAPER);
        assert(framebuffer[(slot.y + slot.height - 1) * UI_LOCK_WIDTH + slot.x + pf.width / 2] < 0xFF);

        assert(app_home_set_card_style(APP_HOME_CARD_STYLE_NONE));
        EpdRect nf = ui_home_card_begin(framebuffer, slot);
        ui_home_card_end(framebuffer, slot);
        assert(nf.width == slot.width && nf.height == slot.height);
        assert(ui_home_card_radius() == UI_HOME_CARD_RADIUS_SOFT);
        for (int y = slot.y; y < slot.y + slot.height; ++y) {
            for (int x = slot.x; x < slot.x + slot.width; ++x) {
                assert(framebuffer[y * UI_LOCK_WIDTH + x] == 255);
            }
        }
        assert(app_home_set_card_style(APP_HOME_CARD_STYLE_SOFT));
    }

    puts("PASS: 2x4 Bento Home grid, isolated partial updates, 1:1 WYSIWYG edit mode (resize/nudge/swap/add/remove/presets/appearance/exit), card border styles and worker quiesce");
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="dashboard-home-") as directory:
    work = Path(directory)
    (work / "epdiy.h").write_text("#pragma once\n")
    (work / "nvs.h").write_text("#pragma once\n")
    src = work / "test.c"
    binary = work / "test"
    src.write_text(unit)
    env, compiler = toolchain(work)
    subprocess.run(compiler + ["-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                               "-fsanitize=address,undefined", "-I" + str(work),
                               "-Imain/ui", "-Imain/settings", "-Imain/services", "-Imain/book",
                               str(src), str(ROOT / "main/ui/ui_image_dither.c"), "-o", str(binary)],
                   cwd=ROOT, env=env, check=True)
    subprocess.run([str(binary)], env=env, check=True)
