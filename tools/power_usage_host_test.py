"""用真实字库、绘图及统计代码验证电量和确认框。/ Test battery history and confirmations with native fonts and drawing."""
from pathlib import Path
import re
import json
import tempfile
import file_ui_host_test as native
from reader_title_style_preview import function
from reading_journal_ui_host_test import source

ROOT = Path(__file__).resolve().parents[1]
PAGE = ROOT / 'main/apps/app_device_settings.c'


def unit(folder):
    code = native.unit().split('typedef struct {char path[288];', 1)[0]
    locale = r'''
#undef ui_tr
static int language;
static const struct {const char *cn,*tw,*en;} strings[] = {
#include "locale_catalog.inc"
};
static const char *ui_tr(const char *s) {
    if (language) for (unsigned i=0;i<sizeof(strings)/sizeof(*strings);++i)
        if (!strcmp(strings[i].cn,s)) return language==1 ? strings[i].tw : strings[i].en;
    return s;
}
'''
    code = '#include <string.h>\n' + locale + code.replace('08:30','20:00').replace('86%','68%')
    code += r'''
#include <unistd.h>
#include <errno.h>
#include <zlib.h>
#include "time/time_sync_policy.h"
#include "ui_power_usage.h"
static uint32_t wall;
static int64_t mono;
static bool mounted=true, guard=true;
static int level;
typedef struct {bool charging;} pmu_snapshot_t;
static pmu_snapshot_t battery;
static const pmu_snapshot_t *device_power_get(void){return &battery;}
static int pmu_battery_percent(const pmu_snapshot_t *p){(void)p;return level;}
static bool pmu_battery_charging(const pmu_snapshot_t *p){return p->charging;}
static int64_t esp_timer_get_time(void){return mono;}
static void *mm_alloc(int owner,int pool,size_t n,int a,int r){
    (void)owner;(void)pool;(void)a;(void)r; return malloc(n);
}
#define MM_OWNER_SYSTEM 0
#define MM_OWNER_FILE_JOB 1
#define MM_POOL_PSRAM 1
#define mm_free free
#define esp_crc32_le crc32
static bool epd_flash_begin(void){return guard;}
static void epd_flash_end(void){assert(guard);}
static int book_store_prepare_data(void){return mounted ? ESP_OK : -1;}
static bool book_store_flash_ready(void){return mounted;}
'''
    code += source('main/services/power_history.c').replace('time(NULL)', 'wall').replace('/flash/', './')
    code += source('main/ui/ui_power_usage.c') + source('main/ui/ui_backup_confirm.c')
    page = PAGE.read_text()
    for key in ('SETTINGS_IOS_CARD_RADIUS','SETTINGS_IOS_CARD_EDGE','SETTINGS_IOS_DIVIDER_GRAY'):
        code += re.search(r'^#define ' + key + ' .*$',page,re.M).group()+'\n'
    code += 'static char s_notice[96];\n'
    code += page[page.index('typedef enum { CONFIG_IDLE'):page.index('static void config_cancel')]
    code += re.search(r'^static const EpdRect recovery_entry.*$',page,re.M).group()+'\n'
    code += function('ui_text_value_box',native.KIT)+'\n'
    for name in ('settings_card','settings_divider','ios_card','ios_divider','ios_section_label','back_header','settings_pair','config_render_controls'):
        code += function(name,PAGE)+'\n'
    code += r'''
static void sample(int seconds,int pct,bool charge,bool asleep){
    mono+=(int64_t)seconds*1000000;wall+=seconds;level=pct;battery.charging=charge;
    power_history_poll(asleep);
}
static void reset_history(void){
    free(history);history=NULL;active=-1;dirty=loaded=false;discontinuity=true;
    next_poll=next_flush=last_valid_us=last_utc=0;live=(power_point_t){0};
}
static void history_tests(void){
    power_view_t v;
    sample(1,80,false,false);power_history_view(&v,false);assert(!v.length);
    wall=1797854400;mounted=false;
    sample(1,80,false,false);
    sample(300,60,false,false);sample(1,60,true,false);
    sample(300,90,true,true);sample(1,90,false,true);sample(300,75,false,false);
    power_history_view(&v,false);
    assert(v.level==75 && v.used==35 && v.period[23].gained==30);
    power_history_flush();assert(active==-1 && dirty);
    mounted=true;guard=false;power_history_flush();assert(active==-1 && dirty);
    guard=true;power_history_flush();assert(active==0 && !dirty);
    sample(301,74,false,false);power_history_flush();assert(active==1);
    FILE *bad=fopen(paths[1],"r+b");assert(bad);assert(fputc(0,bad)==0);fclose(bad);
    reset_history();sample(3000,65,false,false);power_history_view(&v,false);
    assert(active==0 && v.used==35 && v.period[23].gap && v.period[23].gap_delta==-10);
    sample(300,-1,false,false);power_history_view(&v,false);assert(v.level==-1);
    sample(300,60,false,false);power_history_view(&v,false);assert(v.used==35 && v.period[23].gap);
    wall-=10000;sample(1,50,false,false);power_history_view(&v,false);
    assert(v.length==1 && v.used==0);
    sample(8*86400,40,false,false);power_history_view(&v,true);assert(v.length==1 && v.used==0);
    sample(10,38,false,false);
    power_history_flush();assert(history->points[history->count-1].level==38 && !dirty);
    sample(3601,35,false,true);assert(dirty);
    sample(2,35,false,false);assert(!dirty);
    reset_history();sample(300,33,false,false);power_history_view(&v,false);
    // 保留 40→38 的尾段，随后两次缺测共下降 5 个百分点。
    // Keep the 40→38 tail, then separate both gaps (38→35 and 35→33).
    assert(v.length==4 && v.points[1].level==38 && v.used==2);
    assert(v.period[23].gap && v.period[23].gap_delta==-5 && v.period[23].used==0);
    uint32_t sequence=history->sequence;
    wall+=3601;mono+=3601000000LL;level=28;
    power_history_poll_reader();
    assert(dirty && live.level==28 && history->sequence==sequence);
    sample(1,28,false,false);
    assert(!dirty && history->sequence==sequence+1);
    reset_history();remove(paths[0]);remove(paths[1]);
    puts("PASS: charge separation, guard, late mount, CRC fallback, restart gaps, invalid sample, clock rollback and expiry");
}

static void gallery_data(void){
    wall=1797854400-6*86400-20*3600-300;
    const int days[]={92,82,69,62,54,85,58};
    const int hours[]={58,58,57,57,57,57,56,55,52,49,74,92,90,88,85,81,80,79,77,72,68};
    for(int k=0;k<6*288+240;++k){
        int day=k/288, step=k%288, hour=step/12;
        bool charge=false;
        int pct;
        if(day<6){
            int start=days[day],end=days[day+1];
            pct=start+(end-start)*step/288;
            if(day==4){
                charge=step>=105 && step<145;
                pct=step<105 ? 54-step*12/105 : step>=145 ? 85 : 42+(step-105)*43/40;
            }
            if(day==5) pct=step<240 ? 85-step*21/240 : 64-(step-240)*6/48;
        }else{
            charge=hour==9||hour==10;
            pct=hours[hour]+(hours[hour+1]-hours[hour])*(step%12)/12;
        }
        sample(300,pct,charge,k!=0);
    }
    sample(300,68,false,true);
}
int main(int argc,char **argv){
    assert(argc==2 && !chdir(TEST_DIR) && ttf_font_open_builtin()==ESP_OK);
    history_tests();
    ui_power_selection_t sel={.selected=23};
    assert(!ui_power_usage_tap(&sel,608,990));
    assert(ui_power_usage_tap(&sel,77,990)&&sel.selected==22);
    assert(ui_power_usage_tap(&sel,124,800)&&!sel.selected);
    assert(!ui_power_usage_tap(&sel,77,990));
    assert(ui_power_usage_tap(&sel,499,220)&&sel.week&&sel.selected==6);
    assert(ui_power_usage_tap(&sel,198,550)&&sel.selected==1);
    assert(ui_power_usage_tap(&sel,125,220)&&!sel.week&&sel.selected==23);
    gallery_data();
    uint8_t *fb=malloc(684*1216/2);assert(fb);char path[1024];
    for(language=0;language<3;++language)for(font_percent=100;font_percent<=200;font_percent+=10)
        for(int i=0;i<4;++i){
            ui_clear_page(fb);ui_nav_status(fb);
            if(i<2){
                back_header(fb,"保存与恢复");ios_section_label(fb,206,"TF 卡备份");
                config_render_controls(fb);ui_nav_draw(fb,3);ui_backup_confirm(fb,i==1);
            }else{
                power_view_t v;power_history_view(&v,i==3);
                assert(v.level==68 && v.count==(i==3?7:24));
                assert(v.period[v.count-1].last==68);
                assert(v.used==(i==3?110:39));
                assert(v.period[i==3?6:22].used==(i==3?33:5));
                back_header(fb,"电源使用情况");ui_power_usage_draw(fb,&v,i==3?6:22,false);ui_nav_draw(fb,3);
            }
            if(font_percent==100 || font_percent==200){
                snprintf(path,sizeof(path),"%s/%s-%d-%u.raw",argv[1],((const char *[]){"save","restore","hourly","weekly"})[i],language,font_percent);
                save(path,fb);
            }
        }
    reset_history();
    // 额外校验空态、充电中态与断点间隔态在三语与多字号下的渲染不越界。
    // Also verify empty, charging, and gap states across locales and scales.
    for(language=0;language<3;++language)for(font_percent=100;font_percent<=200;font_percent+=100){
        power_view_t empty=(power_view_t){.count=24,.level=68,.period={{.start=1}}};
        ui_clear_page(fb);ui_nav_status(fb);back_header(fb,"电源使用情况");
        ui_power_usage_draw(fb,&empty,23,false);ui_nav_draw(fb,3);
        if(language==0 && font_percent==100){snprintf(path,sizeof(path),"%s/empty-0-100.raw",argv[1]);save(path,fb);}

        power_view_t noclock=(power_view_t){.count=24,.level=68};
        ui_clear_page(fb);ui_nav_status(fb);back_header(fb,"电源使用情况");
        ui_power_usage_draw(fb,&noclock,23,false);ui_nav_draw(fb,3);

        power_view_t gapv=(power_view_t){.count=24,.level=82,.measured=true,.has_gap=true,.used=18,
            .live={.utc=1797854400,.level=82,.charging=1}};
        for(int k=0;k<24;++k) gapv.period[k]=(power_period_t){.start=1797854400-(24-k)*3600,.end=1797854400-(23-k)*3600,.first=-1,.last=-1};
        gapv.period[23]=(power_period_t){.start=1797854400-3600,.end=1797854400,.first=70,.last=82,.used=6,.gained=22,.gap_delta=-4,.gap=true,.measured=true};
        ui_clear_page(fb);ui_nav_status(fb);back_header(fb,"电源使用情况");
        ui_power_usage_draw(fb,&gapv,23,false);ui_nav_draw(fb,3);
        if(language==0 && font_percent==100){snprintf(path,sizeof(path),"%s/charging-gap-0-100.raw",argv[1]);save(path,fb);}
    }
    free(fb);ttf_font_unload();
    puts("PASS: chart hits, actual firmware painting in three languages at eleven scales");
}
'''
    return code.replace('TEST_DIR', json.dumps(folder))


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='mogo-power-history-') as folder:
        native.run(ROOT/'build/power-usage-preview',unit(folder))
