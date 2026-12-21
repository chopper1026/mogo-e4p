#!/usr/bin/env python3
"""中文：首页 2×4 Bento 网格与旧双区域兼容层的真实 NVS 模块回归，不访问设备。
English: Regress the real 2x4 Bento grid and legacy two-region compatibility module against transactional NVS doubles.
"""
from pathlib import Path
import subprocess
import tempfile

from run_reader_baseline import toolchain

ROOT = Path(__file__).resolve().parents[1]
UNIT = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "nvs.h"
static uint8_t disk,pending,disk_style,disk_reading_style,disk_card_style;
static char disk_grid[32], pending_grid[32];
static bool disk_present,grid_present,style_present,reading_style_present,card_style_present;
static bool staged_style,staged_reading_style,staged_card_style,staged_regions,staged_grid,staged;
static bool flash_allowed=true,open_allowed=true,get_allowed=true,set_allowed=true,commit_allowed=true;
static int reads,writes,commits,opens,closes,begins,ends,mode;
bool epd_flash_begin(void){++begins;return flash_allowed;}
void epd_flash_end(void){++ends;}
esp_err_t nvs_open(const char *name,int access,nvs_handle_t *handle){
    assert(!strcmp(name,"read_pico"));++opens;
    if(!open_allowed)return 1;
    *handle=42;mode=access;staged=staged_style=staged_reading_style=staged_card_style=staged_regions=staged_grid=false;return ESP_OK;
}
esp_err_t nvs_get_u8(nvs_handle_t handle,const char *key,uint8_t *value){
    assert(handle==42&&mode==NVS_READONLY);
    if(!strcmp(key,"stats_style")){
        if(!style_present||!get_allowed)return 1;
        *value=disk_style;return ESP_OK;
    }
    if(!strcmp(key,"reading_style")){
        if(!reading_style_present||!get_allowed)return 1;
        *value=disk_reading_style;return ESP_OK;
    }
    if(!strcmp(key,"home_card")){
        if(!card_style_present||!get_allowed)return 1;
        *value=disk_card_style;return ESP_OK;
    }
    assert(!strcmp(key,"home_regions"));++reads;
    if(!disk_present||!get_allowed)return 1;
    *value=disk;return ESP_OK;
}
esp_err_t nvs_get_str(nvs_handle_t handle,const char *key,char *out,size_t *length){
    assert(handle==42&&mode==NVS_READONLY&&!strcmp(key,"home_grid"));
    if(!grid_present||!get_allowed)return 1;
    size_t need=strlen(disk_grid)+1;
    if(*length<need)return 1;
    memcpy(out,disk_grid,need);*length=need;return ESP_OK;
}
esp_err_t nvs_set_u8(nvs_handle_t handle,const char *key,uint8_t value){
    assert(handle==42&&mode==NVS_READWRITE);
    if(!strcmp(key,"stats_style")){staged_style=true;}
    else if(!strcmp(key,"reading_style")){staged_reading_style=true;}
    else if(!strcmp(key,"home_card")){staged_card_style=true;}
    else {assert(!strcmp(key,"home_regions"));staged_regions=true;++writes;}
    if(!set_allowed)return 1;
    pending=value;staged=true;return ESP_OK;
}
esp_err_t nvs_set_str(nvs_handle_t handle,const char *key,const char *value){
    assert(handle==42&&mode==NVS_READWRITE&&!strcmp(key,"home_grid"));
    if(!set_allowed)return 1;
    strncpy(pending_grid,value,sizeof(pending_grid)-1);
    pending_grid[sizeof(pending_grid)-1]=0;
    staged_grid=true;staged=true;return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t handle){
    assert(handle==42&&mode==NVS_READWRITE&&staged);++commits;
    if(!commit_allowed)return 1;
    if(staged_style){disk_style=pending;style_present=true;}
    if(staged_reading_style){disk_reading_style=pending;reading_style_present=true;}
    if(staged_card_style){disk_card_style=pending;card_style_present=true;}
    if(staged_regions){disk=pending;disk_present=true;}
    if(staged_grid){strcpy(disk_grid,pending_grid);grid_present=true;}
    return ESP_OK;
}
void nvs_close(nvs_handle_t handle){assert(handle==42);staged=false;++closes;}
'''
UNIT += '\n#include "' + str(ROOT / "main/settings/home_components.c") + '"\n'
UNIT += r'''
static void reboot(bool legacy){
    s_loaded=false;s_slots[0]=s_slots[1]=APP_HOME_WIDGET_EMPTY;memset(&s_grid,0,sizeof(s_grid));
    app_home_components_init(legacy);
}
static void choice(app_home_widget_t top,app_home_widget_t bottom){
    assert(app_home_component_at(APP_HOME_SLOT_TOP)==top);
    assert(app_home_component_at(APP_HOME_SLOT_BOTTOM)==bottom);
    assert(app_home_components_value_valid(app_home_components_value()));
}
static void select_once(unsigned slot,app_home_widget_t widget,app_home_widget_t top,app_home_widget_t bottom){
    int old_writes=writes,old_commits=commits;
    assert(app_home_component_set(slot,widget));choice(top,bottom);
    assert(writes==old_writes+1&&commits==old_commits+1);
    reboot(false);choice(top,bottom);
}
static void test_bento_grid(void){
    // 1. Fresh device defaults to All-in-One 4-widget preset
    disk_present=false;grid_present=false;
    reboot(false);
    const app_home_grid_t *g=app_home_grid_get();
    assert(g->count==4u && app_home_grid_valid(g));
    assert(app_home_has_widget(APP_HOME_WIDGET_READING)&&app_home_has_widget(APP_HOME_WIDGET_WEATHER));
    assert(app_home_has_widget(APP_HOME_WIDGET_JOURNAL)&&app_home_has_widget(APP_HOME_WIDGET_MINI_LIBRARY));
    assert(!app_home_has_widget(APP_HOME_WIDGET_EMPTY));

    // 2. All 4 presets encode/decode losslessly
    for(unsigned p=0;p<APP_HOME_PRESET_COUNT;++p){
        app_home_grid_t preset={0},decoded={0};
        char enc[APP_HOME_GRID_STR_CAP]={0};
        app_home_grid_preset((app_home_preset_t)p,&preset);
        assert(app_home_grid_valid(&preset));
        assert(app_home_grid_encode(&preset,enc));
        assert(app_home_grid_decode(enc,&decoded));
        assert(decoded.count==preset.count&&memcmp(decoded.items,preset.items,preset.count*sizeof(preset.items[0]))==0);
    }

    // 3. Reject malformed encodings, duplicates, out-of-bounds and overlaps
    app_home_grid_t bad={0};
    assert(!app_home_grid_decode("",&bad)&&!app_home_grid_decode("B2",&bad)&&!app_home_grid_decode("B10",&bad));
    bad.count=2;
    bad.items[0]=(app_home_grid_item_t){APP_HOME_WIDGET_READING,0,0,2,2};
    bad.items[1]=(app_home_grid_item_t){APP_HOME_WIDGET_READING,0,2,2,1};
    assert(!app_home_grid_valid(&bad)); // duplicate widget
    bad.items[1]=(app_home_grid_item_t){APP_HOME_WIDGET_WEATHER,1,1,1,1};
    assert(!app_home_grid_valid(&bad)); // overlap at (1,1)
    bad.items[1]=(app_home_grid_item_t){APP_HOME_WIDGET_WEATHER,1,2,2,1};
    assert(!app_home_grid_valid(&bad)); // col+w > 2

    // 4. Resize edge-nudge + strict collision rejection
    app_home_grid_t work={0},next={0};
    work.count=2;
    work.items[0]=(app_home_grid_item_t){APP_HOME_WIDGET_READING,0,0,2,2};
    work.items[1]=(app_home_grid_item_t){APP_HOME_WIDGET_WEATHER,1,3,1,1};
    // Right-bottom (1,3) 1x1 -> 2x1 nudges left to (0,3)
    assert(app_home_grid_plan_resize(&work,1,2,1,&next));
    assert(next.items[1].col==0&&next.items[1].row==3&&next.items[1].w==2&&next.items[1].h==1);
    // Right-bottom (1,3) 1x1 -> 1x2 nudges up to (1,2)
    assert(app_home_grid_plan_resize(&work,1,1,2,&next));
    assert(next.items[1].col==1&&next.items[1].row==2&&next.items[1].w==1&&next.items[1].h==2);
    // Block (0,3) with Journal -> Weather at (1,3) CANNOT become 2x1 without overlapping Journal
    work.items[work.count++]=(app_home_grid_item_t){APP_HOME_WIDGET_JOURNAL,0,3,1,1};
    assert(!app_home_grid_plan_resize(&work,1,2,1,&next));
    // Same-size swap: Weather (1,3,1x1) <-> Journal (0,3,1x1)
    assert(app_home_grid_plan_move(&work,1,0,3,&next));
    assert(next.items[1].col==0&&next.items[1].row==3&&next.items[2].col==1&&next.items[2].row==3);
    // Cannot move 1x1 onto 2x2 Reading
    assert(!app_home_grid_plan_move(&work,1,0,0,&next));
    // Move 1x1 into empty cell (0,2)
    assert(app_home_grid_plan_move(&work,1,0,2,&next));
    assert(next.items[1].col==0&&next.items[1].row==2);

    // 5. Add, remove, persist across reboot & rollback on commit failure
    assert(app_home_grid_save(&work));
    assert(app_home_grid_add_item(APP_HOME_WIDGET_MINI_LIBRARY,0,2,1,1));
    assert(app_home_grid_get()->count==4u);
    assert(!app_home_grid_add_item(APP_HOME_WIDGET_MINI_LIBRARY,1,2,1,1)); // unique rejected
    reboot(false);
    assert(app_home_grid_get()->count==4u&&app_home_has_widget(APP_HOME_WIDGET_MINI_LIBRARY));
    commit_allowed=false;
    assert(!app_home_grid_remove_item(0)&&app_home_grid_get()->count==4u);
    commit_allowed=true;
    assert(app_home_grid_remove_item(3)&&app_home_grid_get()->count==3u);
    reboot(false);
    assert(app_home_grid_get()->count==3u&&!app_home_has_widget(APP_HOME_WIDGET_MINI_LIBRARY));
    assert(app_home_grid_apply_preset(APP_HOME_PRESET_STAGGERED));
    reboot(false);
    assert(app_home_grid_get()->count==4u&&app_home_grid_get()->items[1].w==1&&app_home_grid_get()->items[1].h==2);

    // 6. Lossless legacy home_regions migration when home_grid is absent
    grid_present=false;disk_present=true;disk=0x11; // top=WEATHER, bottom=READING
    reboot(false);
    assert(app_home_grid_get()->count==2u);
    assert(app_home_grid_get()->items[0].widget==APP_HOME_WIDGET_WEATHER&&app_home_grid_get()->items[0].row==0&&app_home_grid_get()->items[0].w==2&&app_home_grid_get()->items[0].h==2);
    assert(app_home_grid_get()->items[1].widget==APP_HOME_WIDGET_READING&&app_home_grid_get()->items[1].row==2&&app_home_grid_get()->items[1].w==2&&app_home_grid_get()->items[1].h==2);

    // 7. Card border style defaults to SOFT (0), persists PAPER (1) and NONE (2) across reboot, rejects out-of-range
    assert(app_home_card_style()==APP_HOME_CARD_STYLE_SOFT);
    assert(!app_home_set_card_style(APP_HOME_CARD_STYLE_COUNT));
    assert(app_home_set_card_style(APP_HOME_CARD_STYLE_PAPER));
    assert(app_home_card_style()==APP_HOME_CARD_STYLE_PAPER);
    reboot(false);
    assert(app_home_card_style()==APP_HOME_CARD_STYLE_PAPER);
    assert(app_home_set_card_style(APP_HOME_CARD_STYLE_NONE));
    assert(app_home_card_style()==APP_HOME_CARD_STYLE_NONE);
    reboot(false);
    assert(app_home_card_style()==APP_HOME_CARD_STYLE_NONE);
    assert(app_home_set_card_style(APP_HOME_CARD_STYLE_SOFT));
}
int main(void){
    test_bento_grid();
    disk_present=false;grid_present=false;reads=writes=commits=begins=ends=opens=closes=0;
    reboot(false);
    select_once(0,APP_HOME_WIDGET_WEATHER,APP_HOME_WIDGET_WEATHER,APP_HOME_WIDGET_READING);
    assert(disk==0x11);
    select_once(1,APP_HOME_WIDGET_WEATHER,APP_HOME_WIDGET_READING,APP_HOME_WIDGET_WEATHER);
    select_once(0,APP_HOME_WIDGET_EMPTY,APP_HOME_WIDGET_EMPTY,APP_HOME_WIDGET_WEATHER);
    select_once(0,APP_HOME_WIDGET_WEATHER,APP_HOME_WIDGET_WEATHER,APP_HOME_WIDGET_EMPTY);
    select_once(1,APP_HOME_WIDGET_READING,APP_HOME_WIDGET_WEATHER,APP_HOME_WIDGET_READING);
    uint8_t saved=disk;
    int old_writes=writes,old_commits=commits,old_begins=begins,old_ends=ends,old_opens=opens;
    flash_allowed=false;assert(!app_home_component_set(0,APP_HOME_WIDGET_READING));flash_allowed=true;
    choice(APP_HOME_WIDGET_WEATHER,APP_HOME_WIDGET_READING);
    assert(writes==old_writes&&commits==old_commits&&opens==old_opens&&begins==old_begins+1&&ends==old_ends);
    open_allowed=false;assert(!app_home_component_set(0,APP_HOME_WIDGET_READING));open_allowed=true;
    assert(writes==old_writes&&commits==old_commits&&begins==old_begins+2&&ends==old_ends+1);
    set_allowed=false;assert(!app_home_component_set(0,APP_HOME_WIDGET_READING));set_allowed=true;
    assert(commits==old_commits);
    commit_allowed=false;assert(!app_home_component_set(0,APP_HOME_WIDGET_READING));commit_allowed=true;
    choice(APP_HOME_WIDGET_WEATHER,APP_HOME_WIDGET_READING);assert(disk==saved);
    reboot(false);choice(APP_HOME_WIDGET_WEATHER,APP_HOME_WIDGET_READING);
    select_once(0,APP_HOME_WIDGET_EMPTY,APP_HOME_WIDGET_EMPTY,APP_HOME_WIDGET_READING);
    select_once(1,APP_HOME_WIDGET_EMPTY,APP_HOME_WIDGET_EMPTY,APP_HOME_WIDGET_EMPTY);
    assert(!app_home_has_widget(APP_HOME_WIDGET_WEATHER)&&app_home_grid_get()->count==0u);
    select_once(0,APP_HOME_WIDGET_READING,APP_HOME_WIDGET_READING,APP_HOME_WIDGET_EMPTY);
    select_once(1,APP_HOME_WIDGET_READING,APP_HOME_WIDGET_EMPTY,APP_HOME_WIDGET_READING);
    int before=writes,valid_count=0;
    grid_present=false;
    for(unsigned value=0;value<256;++value){
        disk=(uint8_t)value;disk_present=true;
        unsigned top=value&((value&128)?7:3), bottom=(value>>((value&128)?3:2))&((value&128)?7:3);
        bool valid=(value&128)?(top<=4&&bottom<=4&&((value&64)||top==4||bottom==4)):(value>=0x10&&value<=0x1f);
        bool hidden=value>=0x40&&value<0x40+50;
        if(hidden){unsigned index=value-0x40;top=index%5;bottom=index%25/5;valid=true;}
        valid=valid&&(top!=bottom||top==2);
        assert(app_home_components_value_valid((uint8_t)value)==valid);
        reboot(true);
        if(valid){++valid_count;choice((app_home_widget_t)top,(app_home_widget_t)bottom);
            assert(app_home_components_value()==value&&app_home_streak_visible()==!hidden);
            assert(app_home_library_recent()==(hidden?value>=0x40+25:(value&0xc0)==0xc0));}
        assert(writes==before);
    }
    assert(valid_count==84);
    assert(app_home_stats_style()==0);
    assert(!app_home_set_stats_style(3));
    assert(app_home_set_stats_style(2));reboot(false);
    assert(app_home_stats_style()==2&&disk_style==2);
    assert(app_home_reading_style()==APP_HOME_READING_STYLE_EDITORIAL);
    assert(!app_home_set_reading_style(APP_HOME_READING_STYLE_COUNT));
    assert(app_home_set_reading_style(APP_HOME_READING_STYLE_GALLERY));reboot(false);
    assert(app_home_reading_style()==APP_HOME_READING_STYLE_GALLERY&&disk_reading_style==1);
    puts("PASS: 2x4 Bento grid, presets, collision/nudge/swap, lossless legacy migration, all 256 legacy values, independent styles and rollback");
}
'''
with tempfile.TemporaryDirectory(prefix="home-components-") as directory:
    work = Path(directory)
    env, compiler = toolchain(work)
    (work / "nvs.h").write_text("""#pragma once
#include <stddef.h>
#include <stdint.h>
typedef int nvs_handle_t;
typedef int esp_err_t;
#define ESP_OK 0
#define NVS_READONLY 0
#define NVS_READWRITE 1
esp_err_t nvs_open(const char *,int,nvs_handle_t *);
esp_err_t nvs_get_u8(nvs_handle_t,const char *,uint8_t *);
esp_err_t nvs_set_u8(nvs_handle_t,const char *,uint8_t);
esp_err_t nvs_get_str(nvs_handle_t,const char *,char *,size_t *);
esp_err_t nvs_set_str(nvs_handle_t,const char *,const char *);
esp_err_t nvs_commit(nvs_handle_t);
void nvs_close(nvs_handle_t);
""")
    (work / "epdiy.h").write_text("#pragma once\n#include <stdbool.h>\nbool epd_flash_begin(void);\nvoid epd_flash_end(void);\n")
    source, binary = work / "test.c", work / "test"
    source.write_text(UNIT)
    subprocess.run(compiler + ["-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                              "-I" + str(work), str(source), "-o", str(binary)], env=env, check=True)
    subprocess.run([str(binary)], env=env, check=True)
