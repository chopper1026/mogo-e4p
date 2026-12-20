#!/usr/bin/env python3
"""中文：实际续读点击（含 1×1/2×1/1×2/2×2 四尺寸）、反馈区域与返回来源回归。
English: Actual continue-card hits (across 1x1/2x1/1x2/2x2 Bento sizes), bounded feedback and reader return origins.
SPDX-License-Identifier: Apache-2.0
"""
from pathlib import Path
import subprocess, tempfile
from home_cover_cache_host_test import function
from run_reader_baseline import toolchain
from home_library_test_support import doubles

root = Path(__file__).resolve().parents[1]
home = root / 'main/apps/app_dashboard.c'
book = root / 'main/apps/app_book.c'

unit = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "home_components.h"
#include "weather_service.h"
typedef struct {int x,y,width,height;} EpdRect;
#include "ui_home_grid.h"
typedef struct {int now_ms,leaf;} app_ctx_t;
typedef enum {APP_REDRAW_NONE,APP_REDRAW_AREA,APP_REDRAW_PAGE,APP_REDRAW_FULL} app_redraw_t;
typedef struct {app_redraw_t redraw; bool accepted;} app_back_result_t;
static app_back_result_t book_edge_back(app_ctx_t *ctx){(void)ctx;return (app_back_result_t){APP_REDRAW_PAGE,true};}
enum {HOME_ROOT,HOME_COMPONENT,HOME_GOAL,HOME_TIME,READING,SHELF};
enum {UI_GESTURE_PRESS,UI_GESTURE_MOVE,UI_GESTURE_TAP,UI_GESTURE_LONG_PRESS,UI_GESTURE_SWIPE_L,UI_GESTURE_SWIPE_R,UI_GESTURE_SWIPE_U,UI_GESTURE_CANCEL};
typedef struct {int type,x0,y0,x,y;} ui_gesture_event_t;
#define ESP_OK 0
static int s_view=HOME_ROOT;
uint8_t app_home_reading_style(void){return APP_HOME_READING_STYLE_EDITORIAL;}
static bool s_press_pending,s_manual_refresh_pending;
static char s_pending_open_path[288];
static unsigned s_cover_generation;
static int s_cover_next;
static bool s_edit_mode;
static int s_edit_selected = -1;
static bool s_edit_moving;
typedef enum { HOME_EDIT_SHEET_NONE = 0, HOME_EDIT_SHEET_ADD, HOME_EDIT_SHEET_PRESET } home_edit_sheet_t;
static home_edit_sheet_t s_edit_sheet;
static uint8_t s_edit_add_col, s_edit_add_row;
static void edit_exit(void){s_edit_mode=false;s_edit_selected=-1;s_edit_moving=false;s_edit_sheet=HOME_EDIT_SHEET_NONE;}
static void home_sync_active_widgets(void){}
bool home_library_scan_running(void){return false;}
static bool book_cover_jobs_running(void){return false;}
void home_library_pause(void){}
static void book_cover_jobs_cancel(unsigned generation){(void)generation;}
static EpdRect s_pressed,s_area;
#define HOME_REGION_TOP UI_HOME_GRID_TOP
#define HOME_REGION_HEIGHT ((UI_NAV_TOP - HOME_REGION_TOP) / APP_HOME_SLOT_COUNT)
#define WEATHER_REGION_WIDTH 684
#define WEATHER_REGION_HEIGHT 472
static app_home_grid_t mock_grid;
const app_home_grid_t *app_home_grid_get(void){return &mock_grid;}
int app_home_grid_find_widget(const app_home_grid_t *g,app_home_widget_t w){
    for(unsigned i=0;i<g->count;++i)if(g->items[i].widget==w)return (int)i;
    return -1;
}
int app_home_grid_item_at_cell(const app_home_grid_t *g,unsigned col,unsigned row){
    for(unsigned i=0;i<g->count;++i){
        const app_home_grid_item_t *it=&g->items[i];
        if(col>=it->col&&col<it->col+it->w&&row>=it->row&&row<it->row+it->h)return (int)i;
    }
    return -1;
}
bool app_home_has_widget(app_home_widget_t widget){return app_home_grid_find_widget(&mock_grid,widget)>=0;}
bool app_home_grid_resize_item(unsigned i,unsigned w,unsigned h){(void)i;(void)w;(void)h;return false;}
bool app_home_grid_move_item(unsigned i,unsigned c,unsigned r){(void)i;(void)c;(void)r;return false;}
bool app_home_grid_add_item(app_home_widget_t w,unsigned c,unsigned r,unsigned sw,unsigned sh){(void)w;(void)c;(void)r;(void)sw;(void)sh;return false;}
bool app_home_grid_remove_item(unsigned i){(void)i;return false;}
bool app_home_grid_apply_preset(app_home_preset_t p){(void)p;return false;}
uint8_t app_home_card_style(void){return APP_HOME_CARD_STYLE_SOFT;}
static inline EpdRect ui_home_card_face_rect(EpdRect r){return ui_home_card_face_rect_for(r,app_home_card_style());}
static bool s_weather_tomorrow;
static unsigned s_widget_dirty;
static app_weather_view_t weather_view;
static const app_weather_view_t *app_weather_view_stub(void){return &weather_view;}
#define app_weather_view app_weather_view_stub
static int64_t app_weather_now_stub(void){return 0;}
#define app_weather_now app_weather_now_stub
static void ui_weather_ensure_day(const app_weather_view_t *v,int64_t now,bool tomorrow){(void)v;(void)now;(void)tomorrow;}
static void app_components_open(app_ctx_t *ctx,bool city){(void)ctx;(void)city;}
static bool app_weather_request_stub(app_weather_request_t type,const char *query){(void)query;assert(type==APP_WEATHER_FETCH);return true;}
#define app_weather_request app_weather_request_stub
typedef enum {UI_WEATHER_NONE,UI_WEATHER_CITY,UI_WEATHER_TODAY,UI_WEATHER_TOMORROW,UI_WEATHER_REFRESH,UI_WEATHER_SETTINGS} ui_weather_action_t;
static int epd_rotated_display_width(void){return 684;}
static int epd_rotated_display_height(void){return 1216;}
typedef struct {char path[32];} home_book_t;
static home_book_t book={"/sdcard/books/Novel/a.epub"};
static home_book_t *featured(void){return &book;}
static int open_calls,nav=-1;static bool fail_open;
static int ui_nav_hit(int x,int y){(void)x;return y>=1096?2:-1;}
static void ui_nav_request(app_ctx_t *ctx,int tab){(void)ctx;nav=tab;}
static bool app_book_request_open_from_home(const char *path){assert(!strcmp(path,book.path));++open_calls;return !fail_open;}
static int ui_reading_journal_widget_style_hit(EpdRect r,int x,int y){(void)r;(void)x;(void)y;return -1;}
bool app_home_set_stats_style(uint8_t s){(void)s;return true;}
static void app_reading_journal_open(app_ctx_t *ctx){(void)ctx;}
static const app_home_widget_t k_edit_real_widgets[4]={APP_HOME_WIDGET_READING,APP_HOME_WIDGET_MINI_LIBRARY,APP_HOME_WIDGET_WEATHER,APP_HOME_WIDGET_JOURNAL};
static const uint8_t k_edit_sizes[4][2]={{1,1},{2,1},{1,2},{2,2}};
static EpdRect ui_inset_rect(EpdRect r,int inset){return (EpdRect){r.x+inset,r.y+inset,r.width-inset*2,r.height-inset*2};}
'''
unit += '\n'.join(function(n, root / 'main/ui/ui_weather.c') for n in ['is_bento_card_size', 'valid_region', 'is_legacy_full_region', 'bento_refresh_button', 'bento_tabs_rect', 'refresh_button', 'ui_weather_hit'])
unit += doubles()
unit += r'''
static ui_mini_hit_t ui_mini_library_hit(EpdRect r,const home_library_view_t *v,int x,int y){(void)r;(void)v;(void)x;(void)y;return(ui_mini_hit_t){0};}
'''
unit += '\n'.join(function(n, home) for n in [
    'mini_cancel', 'home_item_rect', 'reading_cover_rect_for', 'continue_card_hit_rect_for',
    'control_feedback_area', 'home_book_work_running', 'home_book_work_busy', 'redraw_widgets',
    'mini_select', 'open_home_book', 'request_home_book',
    'edit_preset_btn', 'edit_appear_btn', 'edit_done_btn', 'edit_size_btn',
    'edit_move_btn', 'edit_remove_btn', 'edit_cancel_move_btn', 'empty_home_cta_rect',
    'edit_sheet_box', 'edit_sheet_close_btn',
    'hit', 'control', 'handle_edit_gesture', 'on_gesture'
])
settings = (root / 'main/settings/settings.h').read_text()
a = settings.index('typedef enum {\n    APP_READER_KEY_PREV')
b = settings.index('} app_reader_key_action_t;', a) + len('} app_reader_key_action_t;')
unit += settings[a:b]
unit += r'''
enum {READER_PANEL_NONE,READER_PANEL_TOOLS,READER_PANEL_BACKGROUND};
static void ui_reader_bg_sheet_close(void){}
static struct {struct {char path[32];} book;} s_reader_session;
static bool s_reader_return_home;static int s_reader_panel,s_reader_slider,s_stats_activity_ms;
static bool s_reader_tools_toggle,s_chapter_scrubber_open;
static void reader_chapter_scrubber_reset(void){s_chapter_scrubber_open=false;}
static struct {bool pending;} s_reader_tap;
static void consume_s_reader_tap(void){(void)s_reader_tap;}
static int saved,freed,restored,shelf_page=4,shelf_category=3;
static void save_progress(void){++saved;}
static void free_book(void){++freed;}
static void return_to_cached_shelf(app_ctx_t *ctx){++restored;ctx->leaf=shelf_page;assert(shelf_category==3);}
static bool app_book_reader_body_visible(void){return s_view==READING && s_reader_panel==READER_PANEL_NONE;}
static int jumped;
static app_redraw_t reader_jump_chapter(app_ctx_t *ctx,int dir){(void)ctx;jumped=dir;return APP_REDRAW_PAGE;}
static app_redraw_t turn_page(app_ctx_t *ctx,int d){(void)ctx;(void)d;return APP_REDRAW_AREA;}
static app_redraw_t reader_manual_refresh(app_ctx_t *ctx){(void)ctx;return APP_REDRAW_FULL;}
static void invalidate_prep(void){}
static app_redraw_t reader_toggle_touch(app_ctx_t *ctx){(void)ctx;return APP_REDRAW_PAGE;}
static struct {bool active;} s_dictionary_selection;
static app_redraw_t dictionary_dismiss(void){s_dictionary_selection.active=false;return APP_REDRAW_PAGE;}
static bool s_fl_on;
static int s_fl_applies;
static bool frontlight_ready(void){return true;}
static bool app_settings_frontlight_on(void){return s_fl_on;}
static void app_settings_set_frontlight_on(bool on){s_fl_on=on;}
static unsigned char app_settings_frontlight_brightness(void){return 40;}
static unsigned char app_settings_frontlight_cct(void){return 50;}
static int frontlight_apply(bool on,unsigned char brightness,unsigned char cct){
 (void)brightness;(void)cct;s_fl_on=on;++s_fl_applies;return 0;
}
static bool app_screenshot_capture(app_ctx_t *ctx){(void)ctx;return true;}
'''
unit += '\n'.join(function(n, book) for n in ['reader_return', 'toggle_reader_tools_panel', 'reader_key_action'])
unit += function('reader_controls_key_label', root / 'main/apps/reader_controls_ui.c') + '\n'
unit += r'''
int main(void){app_ctx_t ctx={0};consume_s_reader_tap();
 s_reader_panel=READER_PANEL_NONE;s_reader_tools_toggle=false;toggle_reader_tools_panel();
 assert(s_reader_panel==READER_PANEL_TOOLS&&s_reader_tools_toggle);
 s_reader_panel=2;s_reader_tools_toggle=false;toggle_reader_tools_panel();
 assert(s_reader_panel==READER_PANEL_TOOLS&&!s_reader_tools_toggle);
 s_reader_panel=READER_PANEL_TOOLS;s_reader_tools_toggle=false;s_chapter_scrubber_open=true;toggle_reader_tools_panel();
 assert(s_reader_panel==READER_PANEL_NONE&&s_reader_tools_toggle&&!s_chapter_scrubber_open);

 const app_home_grid_item_t placements[4] = {
   {APP_HOME_WIDGET_READING, 0, 0, 2, 2},
   {APP_HOME_WIDGET_READING, 0, 2, 2, 1},
   {APP_HOME_WIDGET_READING, 1, 0, 1, 2},
   {APP_HOME_WIDGET_READING, 1, 3, 1, 1},
 };
 int points = 0;
 for (unsigned p = 0; p < 4; ++p) {
   mock_grid.count = 1;
   mock_grid.items[0] = placements[p];
   EpdRect card = home_item_rect(&placements[p]);
   EpdRect hit_r = continue_card_hit_rect_for(card);
   EpdRect expected_fb = control_feedback_area(card);
   for (int y = hit_r.y + 8; y < hit_r.y + hit_r.height - 8; y += 29) {
     for (int x = hit_r.x + 8; x < hit_r.x + hit_r.width - 8; x += 29) {
       s_view = HOME_ROOT; nav = -1; int old = open_calls;
       ui_gesture_event_t ev = {UI_GESTURE_PRESS, x, y, x, y};
       assert(on_gesture(&ctx, &ev) == APP_REDRAW_AREA && s_press_pending);
       assert(s_area.x == expected_fb.x && s_area.y == expected_fb.y &&
              s_area.width == expected_fb.width && s_area.height == expected_fb.height);
       ev.type = UI_GESTURE_TAP;
       assert(on_gesture(&ctx, &ev) == APP_REDRAW_NONE);
       assert(open_calls == old + 1 && nav == 1 && !s_press_pending);
       ++points;
     }
   }
   int cx = hit_r.x + hit_r.width / 2, cy = hit_r.y + hit_r.height / 2;
   ui_gesture_event_t ev = {UI_GESTURE_PRESS, cx, cy, cx, cy}; on_gesture(&ctx, &ev);
   ev.type = UI_GESTURE_MOVE; ev.x = 680; assert(on_gesture(&ctx, &ev) == APP_REDRAW_AREA && !s_press_pending);
   int old = open_calls; ev.type = UI_GESTURE_SWIPE_U; on_gesture(&ctx, &ev); assert(open_calls == old);
   ev = (ui_gesture_event_t){UI_GESTURE_PRESS, cx, cy, cx, cy}; on_gesture(&ctx, &ev);
   ev.type = UI_GESTURE_CANCEL; assert(on_gesture(&ctx, &ev) == APP_REDRAW_AREA && !s_press_pending && open_calls == old);
   book.path[0] = 0; ev.type = UI_GESTURE_PRESS; assert(on_gesture(&ctx, &ev) == APP_REDRAW_NONE);
   ev.type = UI_GESTURE_TAP; nav = -1; on_gesture(&ctx, &ev); assert(nav == -1 && open_calls == old);
   strcpy(book.path, "/sdcard/books/Novel/a.epub"); fail_open = true; ev.type = UI_GESTURE_PRESS; on_gesture(&ctx, &ev);
   ev.type = UI_GESTURE_TAP; assert(on_gesture(&ctx, &ev) == APP_REDRAW_AREA && nav == -1); fail_open = false;
 }
 assert(!strcmp(reader_controls_key_label(APP_READER_KEY_HOME),"返回主页"));
 assert(!strcmp(reader_controls_key_label(APP_READER_KEY_BACK),"返回") && reader_key_action(&ctx,APP_READER_KEY_BACK)==APP_REDRAW_PAGE);
 assert(!strcmp(reader_controls_key_label(APP_READER_KEY_PREV_CHAPTER),"上一章") && !strcmp(reader_controls_key_label(APP_READER_KEY_NEXT_CHAPTER),"下一章"));
 s_view=READING;s_reader_panel=READER_PANEL_NONE;
 assert(reader_key_action(&ctx,APP_READER_KEY_PREV_CHAPTER)==APP_REDRAW_PAGE && jumped==-1);
 assert(reader_key_action(&ctx,APP_READER_KEY_NEXT_CHAPTER)==APP_REDRAW_PAGE && jumped==1);
 s_reader_panel=READER_PANEL_TOOLS;
 assert(reader_key_action(&ctx,APP_READER_KEY_PREV_CHAPTER)==APP_REDRAW_NONE && jumped==1);
 assert(!strcmp(reader_controls_key_label(APP_READER_KEY_FRONTLIGHT),"前光开关"));
 s_fl_on=false;s_fl_applies=0;
 assert(reader_key_action(&ctx,APP_READER_KEY_FRONTLIGHT)==APP_REDRAW_NONE&&s_fl_on&&s_fl_applies==1);
 assert(reader_key_action(&ctx,APP_READER_KEY_FRONTLIGHT)==APP_REDRAW_NONE&&!s_fl_on&&s_fl_applies==2);
 for(int via_key=0;via_key<2;++via_key)for(int from_home=0;from_home<2;++from_home){
  s_view=READING;s_reader_panel=READER_PANEL_TOOLS;s_reader_return_home=from_home;
  nav=-1;ctx.leaf=99;int before=freed,before_save=saved;
  strcpy(s_reader_session.book.path,"/a.txt");
  app_redraw_t result=via_key?reader_key_action(&ctx,APP_READER_KEY_HOME):reader_return(&ctx);
  if(from_home)assert(result==APP_REDRAW_NONE&&nav==0&&freed==before&&saved==before_save);
  else assert(result==APP_REDRAW_PAGE&&nav==-1&&s_view==SHELF&&ctx.leaf==4&&freed==before+1&&saved==before_save+1&&s_reader_panel==READER_PANEL_NONE);
 }
 assert(saved==2&&restored==2);
 printf("PASS: 4 Bento reading sizes, %d hit points, cover-feedback bounds, move/cancel/empty/open-failure guards and reader return routes\n", points);
}
'''
with tempfile.TemporaryDirectory(prefix='kiiko-reading-origin-', dir='/private/tmp') as folder:
    work = Path(folder)
    (work / 'epdiy.h').write_text('#pragma once\n')
    c = work / 'test.c'
    binary = work / 'test'
    c.write_text(unit)
    env, compiler = toolchain(work)
    subprocess.run(compiler + ['-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                               '-fsanitize=address,undefined', '-I' + str(work), '-Imain/ui',
                               '-Imain/settings', '-Imain/services', '-Imain/book', '-g',
                               str(c), '-o', str(binary)], cwd=root, env=env, check=True)
    subprocess.run([str(binary)], env=env, check=True)
