#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 chopper1026
# SPDX-License-Identifier: GPL-3.0-only
"""中文：验证传书移动/删除后的 MOBI 阅读状态接续，不访问设备或网络。
English: Verify MOBI state after transfer moves/deletes without devices or networking.
"""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
from home_cover_cache_host_test import ROOT, function

page = ROOT / 'main/apps/app_transfer.c'
unit = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#define ESP_OK 0
static char last[288],old_path[288],new_path[288];
static unsigned saves,forgets,titles,highlight_moves,highlight_removes; static bool full;
static int book_progress_forget(const char *p){assert(!strcmp(p,old_path));++forgets;return 0;}
static int book_progress_move_path(const char *old,const char *next){assert(!strcmp(old,old_path)&&!strcmp(next,new_path));if(full)return -1; ++saves;strcpy(last,next);return book_progress_forget(old);}
static int book_title_clear(const char *p){assert(!strcmp(p,old_path));++titles;return 0;}
static int book_highlight_store_remove(const char *p){assert(!strcmp(p,old_path));++highlight_removes;return ESP_OK;}
static int book_highlight_store_relocate(const char *old,const char *next,uint32_t size,const char *title){
 assert(!strcmp(old,old_path)&&!strcmp(next,new_path)&&size==77&&!title);++highlight_moves;return ESP_OK;
}
static const char *app_settings_system_font_path(void){return "";}
static const char *app_settings_font_path(void){return "";}
static const char *app_settings_wallpaper_path(void){return "";}
static const char *app_settings_book_background_path(void){return "";}
static const char *app_settings_avatar_path(void){return "";}
static const char *app_settings_bookmark_path(void){return "";}
static bool board_sd_path_equal(const char *a,const char *b){return !strcasecmp(a,b);}
static bool app_settings_set_book_background_path(const char *p){(void)p;assert(false);return false;}
static void app_settings_set_avatar_path(const char *p){(void)p;assert(false);}
static void app_settings_set_bookmark_path(const char *p){(void)p;assert(false);}
static int app_settings_lock_style(void){assert(false);return 0;}
static void app_settings_set_lock_style(int style){(void)style;assert(false);}
static void app_settings_set_system_font_path(const char *p){(void)p;assert(false);}
static void app_settings_set_font_path(const char *p){(void)p;assert(false);}
static void app_settings_set_wallpaper_path(const char *p){(void)p;assert(false);}
'''
for name in ('transfer_book_file', 'transfer_file_deleted', 'transfer_file_moved'):
    unit += function(name, page) + '\n'
unit += r'''
int main(void){
 const char *extensions[]={"mobi","MOBI","azw3","AZW3","epub","txt","bin"};
 for(unsigned i=0;i<7;++i){
  snprintf(old_path,sizeof(old_path),"/sdcard/books/old.%s",extensions[i]);
  snprintf(new_path,sizeof(new_path),"/sdcard/books/new.%s",extensions[i]);strcpy(last,old_path);
  saves=forgets=titles=highlight_moves=highlight_removes=0;bool book=i<6;
  assert(transfer_book_file(old_path)==book); full=true; assert(transfer_file_moved(old_path,new_path,77)==!book && !saves && !forgets && !titles); full=false; assert(transfer_file_moved(old_path,new_path,77));
  assert(saves==book&&forgets==book&&titles==book&&!strcmp(last,book?new_path:old_path));
  assert(highlight_moves==(book?2u:0u));
  saves=forgets=titles=0;transfer_file_deleted(old_path);
  assert(!saves&&forgets==book&&titles==book&&highlight_removes==book);
 }
 assert(!transfer_book_file("/sdcard/bad.mobi.exe"));
 assert(!transfer_book_file("/sdcard/bad.azw3.exe"));
 puts("PASS: AZW3/MOBI/TXT/EPUB transfer moves preserve progress and latest path; deletes clear state; unrelated files stay untouched");
}
'''
with tempfile.TemporaryDirectory(prefix='mogo-mobi-product-') as directory:
    source, executable = Path(directory) / 'test.c', Path(directory) / 'test'
    source.write_text(unit)
    compiler = os.environ.get('CC', 'cc')
    extra = []
    modern = Path('/Library/Developer/CommandLineTools/usr/bin/clang')
    if sys.platform == 'darwin' and 'CC' not in os.environ and modern.exists():
        compiler = str(modern)
        extra = ['-isysroot', '/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk']
    subprocess.run([compiler, *extra, '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                    str(source), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
