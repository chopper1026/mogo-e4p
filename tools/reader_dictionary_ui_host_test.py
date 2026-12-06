#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 chopper1026
# SPDX-License-Identifier: GPL-3.0-only
"""中文：运行真实阅读页编排，核对长按划线悬浮框、查词切换、释放、取消、关闭和迟到结果。
English: Run real reader orchestration for hold/floating highlight menu/dictionary switch, cancel, dismissal and stale results.
"""
from pathlib import Path
import subprocess, tempfile
from home_cover_cache_host_test import function

ROOT = Path(__file__).resolve().parents[1]
BOOK = ROOT / "main/apps/app_book.c"

unit = r'''
#include <assert.h>
#define READER_WIDTH 684
#define READER_HEIGHT 1216
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui_gesture.h"
#include "reader_selection.h"
#include "book_dictionary.h"
#include "book_highlight_store.h"
#include "ui_reader_dictionary.h"
#include "ui_reader_highlight.h"
#define UI_LOCK_WIDTH 684
#define UI_LOCK_HEIGHT 1216
enum {READING,SHELF,MODE_DU};
static int s_view=READING,s_mode;static const char *s_text="踽踽独行";static size_t s_text_len=12;
static bool s_toolbar,s_clear_confirm,s_landscape_notice_open,storage;
static reader_selection_t s_dictionary_selection;static ui_reader_dictionary_t s_dictionary_view;
static book_dictionary_result_t s_dictionary_result;static size_t s_dictionary_history[128],s_dictionary_history_count;
static size_t s_dictionary_character,s_dictionary_chapter;static int64_t s_dictionary_feedback_ms;
static bool s_dictionary_feedback_pending,s_dictionary_presented;static EpdRect s_area;
static book_highlights_t s_highlights;static bool s_highlights_loaded;
static ui_reader_highlight_menu_t s_highlight_menu;static uint32_t s_highlight_active_id;
static bool s_highlight_rehighlight_mode,s_highlight_existing_hold;
static char s_reader_notice[128];static int64_t s_reader_notice_until;
static struct {struct {size_t page,chapter;}position;struct {char path[256];uint32_t file_size;char title[128];char chapter_title[96];}book;}s_reader_session;
static int64_t s_dictionary_notice_until;
static unsigned generation=1,queries,cancels,draws,note_opens,saves;static bool pending,ready,map_missing,card_book=true;static size_t fixture_pages=1;
static book_layout_glyph_t glyphs[]={{0,3,10,120,30,40},{3,3,40,120,30,40},{6,3,70,120,30,40},{9,3,100,120,30,40}};
const book_layout_glyph_t *book_layout_glyphs(size_t page,size_t *n){(void)page;*n=4;return map_missing?NULL:glyphs;}
uint32_t book_layout_generation(void){return generation;}
bool book_layout_vertical(void){return false;}
static bool highlight_card_book(void){return card_book;}
static void highlights_snapshot_load(void){s_highlights_loaded=true;}
static int64_t highlight_now_timestamp(void){return 1733376000;}
static void highlight_chapter_title(uint16_t ch,char *out,size_t cap){snprintf(out,cap,"第 %u 章",(unsigned)ch+1);}
static bool highlight_note_begin(uint32_t id){assert(id!=0);++note_opens;return true;}
esp_err_t book_highlight_store_save(book_highlights_t *list){(void)list;++saves;return ESP_OK;}
static void reader_dictionary_cancel(void){++cancels;pending=false;}
static bool reader_dictionary_start(book_dictionary_kind_t kind,const char *q){assert(kind==s_dictionary_view.kind&&q&&*q);++queries;pending=true;return true;}
static bool reader_dictionary_poll(book_dictionary_result_t *r){if(!ready)return false;ready=false;pending=false;r->status=BOOK_DICTIONARY_OK;return true;}
static void invalidate_prep(void){}
static void lock_draw(void){}
static void unlock_draw(void){}
static void copy_text(char *to,size_t cap,const char *from){snprintf(to,cap,"%s",from);}
static bool usb_storage_active(void){return storage;}
static const char *s_font_path="reader.ttf",*active_font="reader.ttf";
static uint64_t s_font_layout_key,active_font_layout_key;
static const char *ttf_font_path(void){return active_font;}
static uint64_t ttf_font_layout_key(void){return active_font_layout_key;}
static void render(app_ctx_t *ctx,uint8_t *fb){(void)ctx;(void)fb;++draws;}
EpdRect ui_reader_dictionary_selection_ex(uint8_t *fb,const reader_selection_t *s,const book_layout_glyph_t *g,size_t n,bool vertical){(void)fb;(void)vertical;uint32_t a,b;assert(reader_selection_range(s,g,n,&a,&b));return(EpdRect){10,120,120,45};}
ui_dictionary_action_t ui_reader_dictionary_action(const ui_reader_dictionary_t *v,int x,int y){
    if(y<v->top)return UI_DICTIONARY_CLOSE;
    if(v->kind!=BOOK_DICTIONARY_CHINESE && x==410)return UI_DICTIONARY_EN_EN;
    if(y==v->top+500 && x==50 && v->offset)return UI_DICTIONARY_PREV;
    if(y==v->top+500 && x==550 && v->next_offset)return UI_DICTIONARY_NEXT;
    return UI_DICTIONARY_NONE;
}
size_t ui_reader_dictionary_next_page(const book_dictionary_result_t *r,size_t off){return r->status==BOOK_DICTIONARY_OK && off+1<fixture_pages ? off+1 : 0;}
static bool stub_menu_layout(ui_reader_highlight_menu_t *menu,ui_hl_menu_mode_t mode,bool can_hl,bool can_dict,bool has_note,EpdRect bounds,int sw,int sh,int top_safe){
    (void)bounds;(void)sw;(void)sh;(void)top_safe;
    memset(menu,0,sizeof(*menu));menu->mode=mode;menu->can_highlight=can_hl;menu->can_dictionary=can_dict;menu->has_note=has_note;
    if(mode==UI_HL_MENU_SELECT){
        if(can_hl)menu->actions[menu->count++]=UI_HL_ACTION_HIGHLIGHT;
        if(can_dict)menu->actions[menu->count++]=UI_HL_ACTION_DICTIONARY;
    } else if(mode==UI_HL_MENU_JUST_SAVED){
        menu->actions[menu->count++]=UI_HL_ACTION_NOTE;
        menu->actions[menu->count++]=UI_HL_ACTION_DELETE;
    } else if(mode==UI_HL_MENU_EXISTING){
        menu->actions[menu->count++]=UI_HL_ACTION_NOTE;
        menu->actions[menu->count++]=UI_HL_ACTION_REHIGHLIGHT;
        menu->actions[menu->count++]=UI_HL_ACTION_DELETE;
        if(can_dict)menu->actions[menu->count++]=UI_HL_ACTION_DICTIONARY;
    }
    menu->box=(EpdRect){100,40,400,68};
    for(int i=0;i<menu->count;++i)menu->buttons[i]=(EpdRect){100+i*100,40,100,68};
    return menu->count>0;
}
bool ui_reader_highlight_menu_layout(ui_reader_highlight_menu_t *m,ui_hl_menu_mode_t mode,bool ch,bool cd,bool hn,EpdRect b,int sw,int sh,int ts){return stub_menu_layout(m,mode,ch,cd,hn,b,sw,sh,ts);}
ui_hl_action_t ui_reader_highlight_menu_hit(const ui_reader_highlight_menu_t *m,int x,int y){
    if(m->mode==UI_HL_MENU_NONE||y<m->box.y||y>=m->box.y+m->box.height||x<m->box.x||x>=m->box.x+m->box.width)return UI_HL_ACTION_NONE;
    for(int i=0;i<m->count;++i)if(x<m->buttons[i].x+m->buttons[i].width)return m->actions[i];
    return UI_HL_ACTION_NONE;
}
static app_redraw_t dictionary_dismiss(void);
'''

for name in (
    "dictionary_cancel",
    "dictionary_dismiss",
    "dictionary_long_drag",
    "dictionary_query",
    "dictionary_update_next_page",
    "dictionary_union",
    "dictionary_handle",
    "highlight_selection_bounds",
    "highlight_open_menu",
    "highlight_open_dictionary",
    "dictionary_gesture",
    "dictionary_tick",
):
    unit += function(name, BOOK) + "\n"

unit += r'''
static uint8_t fb[684*1216/2];static app_touch_t touch;
static app_ctx_t ctx;
static app_redraw_t event_at(ui_gesture_type_t type,int x0,int y0,int x,int y){ui_gesture_event_t e={.type=type,.x0=x0,.y0=y0,.x=x,.y=y};bool handled=false;return dictionary_gesture(&ctx,&e,&handled);}
static app_redraw_t event(ui_gesture_type_t type,int x,int y){return event_at(type,15,130,x,y);}
int main(void){
 ctx.fb=fb;ctx.touch=&touch;ctx.now_ms=500;memset(fb,255,sizeof(fb));
 book_highlights_init(&s_highlights,"/sdcard/books/demo.txt",12,"测试书");s_highlights_loaded=true;
 assert(dictionary_long_drag(&ctx));s_toolbar=true;assert(!dictionary_long_drag(&ctx));s_toolbar=false;
 s_landscape_notice_open=true;assert(!dictionary_long_drag(&ctx));s_landscape_notice_open=false;

 // 1) TF 卡书籍：长按拖动松手后弹出悬浮框（划线 / 查词），不直接发查词。
 unsigned before=queries;
 assert(event(UI_GESTURE_LONG_PRESS,15,130)==APP_REDRAW_AREA);
 assert(s_dictionary_selection.active&&s_dictionary_selection.dragging&&queries==before);
 ctx.now_ms=650;assert(event(UI_GESTURE_MOVE,115,130)==APP_REDRAW_AREA);
 assert(!strcmp(s_dictionary_selection.query,"踽踽独行")&&queries==before);
 assert(event(UI_GESTURE_RELEASE,115,130)==APP_REDRAW_PAGE&&queries==before&&s_highlight_menu.mode==UI_HL_MENU_SELECT&&!s_dictionary_view.open);
 // 点击「查词」按钮（第 2 个按钮 x=250,y=60）打开字典卡片。
 assert(event_at(UI_GESTURE_TAP,250,60,250,60)==APP_REDRAW_PAGE&&queries==before+1&&s_dictionary_view.open&&s_highlight_menu.mode==UI_HL_MENU_NONE);
 ready=true;assert(dictionary_tick(&ctx)==APP_REDRAW_PAGE&&!s_dictionary_view.loading);
 assert(event(UI_GESTURE_SWIPE_L,15,130)==APP_REDRAW_PAGE&&!s_dictionary_selection.active);

 // 2) 点击「划线」立即保存并就地切换为「写注释」「删除」，点空白保留划线退出。
 assert(event(UI_GESTURE_LONG_PRESS,15,130)==APP_REDRAW_AREA);
 assert(event(UI_GESTURE_RELEASE,45,130)==APP_REDRAW_PAGE&&s_highlight_menu.mode==UI_HL_MENU_SELECT);
 assert(event_at(UI_GESTURE_TAP,150,60,150,60)==APP_REDRAW_PAGE&&s_highlights.count==1&&saves==1&&s_highlight_menu.mode==UI_HL_MENU_JUST_SAVED);
 assert(event_at(UI_GESTURE_TAP,50,500,50,500)==APP_REDRAW_PAGE&&!s_dictionary_selection.active&&s_highlights.count==1);

 // 3) 长按已划线区域自动框选整条，松手弹出「写注释 / 重新划线 / 删除 / 查词」。
 assert(event(UI_GESTURE_LONG_PRESS,15,130)==APP_REDRAW_AREA&&s_highlight_existing_hold&&s_highlight_active_id==1);
 assert(event(UI_GESTURE_RELEASE,15,130)==APP_REDRAW_PAGE&&!s_highlight_existing_hold&&s_highlight_menu.mode==UI_HL_MENU_EXISTING);
 // 点「写注释」进入注释编辑页回调。
 assert(event_at(UI_GESTURE_TAP,150,60,150,60)==APP_REDRAW_PAGE&&note_opens==1);
 // 点「删除」清空划线并关闭悬浮框。
 assert(event_at(UI_GESTURE_TAP,350,60,350,60)==APP_REDRAW_PAGE&&s_highlights.count==0&&saves==2&&!s_dictionary_selection.active);

 // 4) 拖动取消、布局代次失效、USB 与切字体失效。
 assert(event(UI_GESTURE_LONG_PRESS,15,130)==APP_REDRAW_AREA);before=queries;
 assert(event(UI_GESTURE_CANCEL,15,130)==APP_REDRAW_AREA&&!s_dictionary_selection.active&&queries==before);
 assert(event(UI_GESTURE_LONG_PRESS,15,130)==APP_REDRAW_AREA);assert(event(UI_GESTURE_RELEASE,15,130)==APP_REDRAW_PAGE);
 ++generation;assert(dictionary_tick(&ctx)==APP_REDRAW_PAGE&&!s_dictionary_selection.active);
 --generation;assert(event(UI_GESTURE_LONG_PRESS,15,130)==APP_REDRAW_AREA);storage=true;
 assert(dictionary_tick(&ctx)==APP_REDRAW_PAGE&&!s_dictionary_selection.active);storage=false;
 assert(event(UI_GESTURE_LONG_PRESS,15,130)==APP_REDRAW_AREA);active_font="changed.ttf";
 assert(dictionary_tick(&ctx)==APP_REDRAW_PAGE&&!s_dictionary_selection.active);active_font="reader.ttf";

 // 5) 内置书籍（card_book=false）直接查词并保留完整英汉/英英翻页。
 card_book=false;
 s_text="Book";s_text_len=4;
 for(unsigned i=0;i<4;++i)glyphs[i]=(book_layout_glyph_t){i,1,10+i*20,120,20,40};
 assert(event(UI_GESTURE_LONG_PRESS,15,130)==APP_REDRAW_AREA&&!strcmp(s_dictionary_selection.query,"Book"));
 assert(event(UI_GESTURE_RELEASE,15,130)==APP_REDRAW_PAGE&&s_dictionary_view.open&&s_dictionary_view.kind==BOOK_DICTIONARY_EN_ZH);
 fixture_pages=3;ready=true;assert(dictionary_tick(&ctx)==APP_REDRAW_PAGE);
 ui_gesture_event_t tap={.type=UI_GESTURE_TAP,.x0=550,.y0=s_dictionary_view.top+500};bool handled=false;
 assert(dictionary_gesture(&ctx,&tap,&handled)==APP_REDRAW_PAGE&&s_dictionary_view.offset==1&&s_dictionary_view.next_offset==2);
 tap.x0=410;
 assert(dictionary_gesture(&ctx,&tap,&handled)==APP_REDRAW_PAGE&&s_dictionary_view.kind==BOOK_DICTIONARY_EN_EN);
 assert(dictionary_dismiss()==APP_REDRAW_PAGE);
 book_highlights_free(&s_highlights);
 puts("PASS: integrated highlight menu, save/note/delete/existing hold, dictionary lookup and invalidation");
}
'''

with tempfile.TemporaryDirectory(dir=ROOT / "build") as folder:
    work = Path(folder)
    (work / "test.c").write_text(unit)
    header = (ROOT / "tools/ui_gesture_stubs/app.h").read_text()
    header += "\ntypedef enum { APP_REDRAW_NONE, APP_REDRAW_AREA, APP_REDRAW_PAGE } app_redraw_t;\n"
    (work / "app.h").write_text(header)
    # 屏蔽 book_highlight_store.c 中的磁盘保存，只复用其内存模型函数。
    store_src = (ROOT / "main/book/book_highlight_store.c").read_text()
    store_src = store_src.replace(
        "esp_err_t book_highlight_store_save(book_highlights_t *list) {",
        "esp_err_t book_highlight_store_save_unused(book_highlights_t *list) {",
    )
    (work / "store.c").write_text(store_src)
    subprocess.run(
        [
            "cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
            "-fsanitize=address,undefined", "-ffunction-sections", "-fdata-sections",
            "-I" + str(work),
            "-I" + str(ROOT / "tools/ui_gesture_stubs"),
            "-I" + str(ROOT / "main/ui"),
            "-I" + str(ROOT / "main/book"),
            "-I" + str(ROOT / "main/services"),
            "-I" + str(ROOT / "tools/book_layout_stubs"),
            "-I" + str(ROOT / "tools/book_source_host_stubs"),
            str(work / "test.c"),
            str(work / "store.c"),
            str(ROOT / "main/book/reader_selection.c"),
            "-o", str(work / "test"),
        ],
        check=True,
    )
    subprocess.run([str(work / "test")], check=True)
