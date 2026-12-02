#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# 中文：验证按键页真实命中、十二项独立保存及原位返回。/ English: Exercise actual hit targets, all twelve edits and contextual return.
from pathlib import Path
import subprocess
import tempfile
from home_cover_cache_host_test import function
from reader_title_style_preview import enum_block

root = Path(__file__).resolve().parents[1]
book = root / 'main/apps/app_book.c'
settings = root / 'main/settings/settings.h'
source = book.read_text()
unit = '''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
typedef struct {int x,y,width,height;} EpdRect;
typedef struct {int64_t now_ms;} app_ctx_t;
enum {READER_PANEL_NONE, READER_PANEL_KEY_SETTINGS, READER_PANEL_KEY_PICKER, READER_PANEL_REFRESH_SETTINGS, APP_REDRAW_NONE, APP_REDRAW_PAGE};
#define APP_KEY_UP 3
#define UI_LOCK_WIDTH 684
#define UI_LOCK_HEIGHT 1216
static int s_reader_panel;
static unsigned s_key_tab;
static int64_t s_reader_notice_until;
static char s_reader_key_error[64],s_reader_notice[128];
static bool volume,reverse,allow,save;
static void invalidate_prep(void){}
static bool app_settings_reader_volume_turn(void){return volume;}
static bool app_settings_reader_volume_reverse(void){return reverse;}
static void app_settings_set_reader_volume_turn(bool on){volume=on;}
static bool app_settings_set_reader_volume_reverse(bool on){reverse=on;return true;}
static void copy_text(char *out,size_t cap,const char *s){snprintf(out,cap,"%s",s);}
static bool ui_rect_hit(EpdRect r,int x,int y){return x>=r.x&&x<r.x+r.width&&y>=r.y&&y<r.y+r.height;}
'''
unit += enum_block(settings,'APP_READER_KEY_PREV','app_reader_key_action_t') + enum_block(settings,'APP_KEY_SINGLE','app_key_gesture_t')
unit += '''
static app_key_gesture_t s_key_gesture;
static unsigned seen[4][3];
static app_reader_key_action_t picked;
static bool app_settings_set_key_binding(unsigned k,app_key_gesture_t g,app_reader_key_action_t a){
 assert(k<4&&g<3);if(save){++seen[k][g];picked=a;}return save;
}
static bool app_settings_key_binding_allowed(unsigned k,app_key_gesture_t g,app_reader_key_action_t a){(void)k;(void)g;(void)a;return allow;}
'''
unit += source[source.index('#define KEY_SETTINGS_TOP'):source.index('static void draw_key_settings')]
unit += source[source.index('static const app_reader_key_action_t s_reader_key_order'):source.index('static void draw_key_picker')]
unit += function('reader_sheet_back_rect',book) + '\n'
a = function('reader_panel_action',book)
unit += 'static int hit(app_ctx_t *ctx,int x,int y){\n'+a[a.index('    if (s_reader_panel == READER_PANEL_KEY_SETTINGS ||'):a.index('    if (s_reader_panel == READER_PANEL_CHROME_SETTINGS ||')]+'return APP_REDRAW_NONE;}\n'
unit += r'''
int main(void){
 app_ctx_t ctx={0};s_reader_panel=READER_PANEL_KEY_SETTINGS;
 unsigned order[]={1,0,2,3};
 for(unsigned t=0;t<4;++t){
  EpdRect tab=reader_key_card(t);assert(s_reader_key_slots[t]==order[t]);
  hit(&ctx,tab.x+1,tab.y+1);assert(s_key_tab==t&&!strcmp(s_key_names[t],(const char*[]){"中键","左键","右键","上键"}[t]));
  assert(hit(&ctx,tab.x+tab.width,tab.y+1)==APP_REDRAW_NONE);
  for(int g=0;g<3;++g){
   EpdRect row=reader_key_row_rect(g);assert(row.y>=tab.y+tab.height&&row.y+row.height<=reader_key_row_rect(g+1).y);
   assert(s_key_gestures[g][0]&&hit(&ctx,row.x+10,row.y+10)==APP_REDRAW_PAGE&&s_reader_panel==READER_PANEL_KEY_PICKER&&s_key_gesture==(app_key_gesture_t)g);
   int index=2+(t+g)%2;EpdRect pick=reader_key_action_card(index);save=false;allow=false;hit(&ctx,pick.x+1,pick.y+1);
   assert(s_reader_panel==READER_PANEL_KEY_PICKER&&strstr(s_reader_key_error,"触摸开关"));
   allow=true;hit(&ctx,pick.x+1,pick.y+1);assert(strstr(s_reader_key_error,"保存失败"));
   save=true;hit(&ctx,pick.x+1,pick.y+1);assert(s_reader_panel==READER_PANEL_KEY_SETTINGS&&s_key_tab==t&&seen[order[t]][g]==1);
   assert(picked==(index==2?APP_READER_KEY_PREV_CHAPTER:APP_READER_KEY_NEXT_CHAPTER));
   EpdRect lock=reader_key_action_card(KEY_ACTION_COUNT-1);
   s_reader_panel=READER_PANEL_KEY_PICKER;
   assert(reader_key_action_count()==12+(t==3));
   assert(hit(&ctx,lock.x+1,lock.y+1)==(t==3?APP_REDRAW_PAGE:APP_REDRAW_NONE));
   if(t==3) assert(picked==APP_READER_KEY_LOCK&&seen[APP_KEY_UP][g]==2);
   s_reader_panel=READER_PANEL_KEY_SETTINGS;
  }
 }
 // 逐键验证动作、间隙与返回热区。/ Check the actions, gutters and Back for each key.
 for(unsigned tab=0;tab<4;++tab){
  s_key_tab=tab;
  for(int i=0;i<reader_key_action_count();++i){
   s_reader_panel=READER_PANEL_KEY_PICKER;EpdRect r=reader_key_action_card(i);
   assert(r.y>reader_sheet_back_rect(reader_key_picker_top()).y+64 && r.y+r.height<=1164);
   assert(r.height>=64 && hit(&ctx,r.x+r.width-1,r.y+r.height-1)==APP_REDRAW_PAGE && picked==s_reader_key_order[i]);
   if(i%2==0 && i+1<reader_key_action_count()){EpdRect next=reader_key_action_card(i+1);s_reader_panel=READER_PANEL_KEY_PICKER;
    assert(r.y==next.y && r.x+r.width<next.x && hit(&ctx,r.x+r.width,r.y+1)==APP_REDRAW_NONE);}
  }
 }
 assert(s_reader_key_order[10]==APP_READER_KEY_SCREENSHOT && s_reader_key_order[11]==APP_READER_KEY_NONE);
 s_reader_panel=READER_PANEL_KEY_PICKER;EpdRect back=reader_sheet_back_rect(reader_key_picker_top());
 assert(hit(&ctx,back.x+1,back.y+1)==APP_REDRAW_PAGE && s_reader_panel==READER_PANEL_KEY_SETTINGS);
 s_reader_panel=READER_PANEL_KEY_PICKER;
 assert(hit(&ctx,342,reader_key_picker_top()-1)==APP_REDRAW_PAGE && s_reader_panel==READER_PANEL_NONE);
 s_reader_panel=READER_PANEL_KEY_SETTINGS;
 for(int i=3;i<5;++i){EpdRect r=reader_key_row_rect(i);assert(r.y+r.height<=1216);hit(&ctx,r.x+1,r.y+1);}assert(volume&&reverse);
 puts("PASS: physical tab order, all twelve hit targets, failure stays in picker, contextual return and volume controls");
}
'''
with tempfile.TemporaryDirectory() as folder:
    c, exe = Path(folder)/'keys.c', Path(folder)/'keys'
    c.write_text(unit)
    subprocess.run(['cc','-std=gnu11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(c),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
