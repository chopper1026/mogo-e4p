/* SPDX-License-Identifier: Apache-2.0
 * 中文：独立锁屏输入循环；禁止触摸键、蓝牙、拿起或冷启动绕过密码。
 * English: Isolated locked-input loop; touch keys, BLE, pickup and cold starts cannot bypass authentication.
 * 用户修订：读取失败或确认未开启时直接返回；正常读取的已有密码必须摘要验证，模糊缓存与局部输入保持。
 * User revision: return for read failure or confirmed disabled state; require digest verification for readable enabled PINs, retaining cached frost and local input.
 */
#include "../ui/ui_locale.h"
#include "lock_screen.h"
#include "platform/s31_input.h"
#include "lock_pin.h"
#include "lock_calendar.h"
#include "lock_clock.h"
#include "settings.h"
#include "ui_pinpad.h"
#include "ui_kit.h"
#include "ui_builtin_image.h"
#include "sleep.h"
#include "boot_state.h"
#include "display.h"
#include "display_orientation.h"
#include "display_refresh.h"
#include "device_power.h"
#include "ble_page_turner.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#define FRAME_BYTES (684u*1216u/2u)
#ifndef LOCK_SCREEN_CACHE_PARENT
#define LOCK_SCREEN_CACHE_PARENT "/sdcard/.readpico"
#endif
#define LOCK_ART_PATH LOCK_SCREEN_CACHE_PARENT "/locks/pin-background.bin"
// 浅睡（无整机断电）不保存锁屏缓存：锁屏等待期间面板与 back_fb 已停在锁屏图上，
// 唤醒后 restore_art 直接从 SPIRAM 里的现有 fb 重绘，不依赖这份缓存；只在真断电/定时关机前保存一次即可。
// Light sleep (no full power-off) never saves the lock cache: during the locked wait the panel and back_fb
// already hold the lock image, so on wake restore_art simply repaints from the existing SPIRAM fb, which
// never depends on this cache. Save it only before a real power-off / timed shutdown handoff.
#define ART_MAGIC UINT32_C(0x50414432)
#define ART_MAGIC_RLE UINT32_C(0x50414433)
typedef struct {uint32_t magic,rotation,style,checksum;uint64_t wallpaper;} art_header_t;
static uint32_t checksum(const uint8_t *bytes){uint32_t h=2166136261u;for(unsigned i=0;i<FRAME_BYTES;++i)h=(h^bytes[i])*16777619u;return h;}
static uint64_t wallpaper_key(void){
    if(app_settings_lock_style()==4)return lock_calendar_key();
    // 背景选择参与缓存身份，切换后不能复用另一种背景。/ Include the ticket background in the cache identity.
    if(app_settings_lock_style()==0)return app_settings_ticket_background()==APP_TICKET_BACKGROUND_COVER
        ?UINT64_C(0x5449434b45543035):UINT64_C(0x5449434b45543036);
    if(app_settings_lock_style()==2)return UINT64_C(0x434f4c4c41474535);
    if(app_settings_lock_style()!=1 && app_settings_lock_style()!=3)return 0;
    const char *path=app_settings_lock_style()==3?app_settings_bookmark_path():app_settings_wallpaper_path();
    uint64_t key=UINT64_C(14695981039346656037);
    for(const unsigned char *p=(const unsigned char*)path;*p;++p)key=(key^*p)*UINT64_C(1099511628211);
    struct stat st;
    if(stat(path,&st)==0){
        uint64_t info[2]={(uint64_t)st.st_size,(uint64_t)st.st_mtime};
        const unsigned char *bytes=(const unsigned char*)info;
        for(unsigned i=0;i<sizeof(info);++i)key=(key^bytes[i])*UINT64_C(1099511628211);
    }
    if (app_settings_lock_style() == 1) {
        uint8_t mode = (uint8_t)app_settings_wallpaper_mode();
        key = (key ^ mode) * UINT64_C(1099511628211);
        // 壁纸色调升级后不复用旧密码背景。/ Do not reuse pre-tone wallpaper PIN backgrounds.
        key = (key ^ UINT64_C(0x57414c4c544f4e32)) * UINT64_C(1099511628211);
    }
    return key;
}
// RLE 载荷：每两个字节一个游程 (count, value)，count 1..255，value 为 4bpp 字节；解出后与原帧逐字节同长。
// RLE payload: pairs of (count, value), count 1..255, value a 4bpp byte; decodes to the same length as the raw frame.
static bool lock_art_decode(const uint8_t *payload, size_t payload_len, uint8_t *out, size_t out_len){
    size_t si=0,di=0;
    while(si+2<=payload_len){
        uint8_t count=payload[si++];
        uint8_t value=payload[si++];
        if(count==0||di+count>out_len)return false;
        memset(out+di,value,count);
        di+=count;
    }
    return si==payload_len && di==out_len;
}
static size_t lock_art_encode(const uint8_t *frame, size_t frame_len, uint8_t *out, size_t out_cap){
    size_t si=0,di=0;
    while(si<frame_len){
        uint8_t value=frame[si];
        size_t run=1;
        while(si+run<frame_len && frame[si+run]==value)run++;
        size_t remaining=run;
        while(remaining>0){
            uint8_t chunk=remaining>255?255:(uint8_t)remaining;
            if(di+2>out_cap)return 0;
            out[di++]=chunk;
            out[di++]=value;
            remaining-=chunk;
        }
        si+=run;
    }
    return di;
}
bool lock_screen_restore(uint8_t *frame){
    if(!frame || app_settings_lock_style()==APP_LOCK_STYLE_CLOCK)return false;
    FILE *f=fopen(LOCK_ART_PATH,"rb");if(!f)return false;art_header_t h;
    if(fread(&h,1,sizeof(h),f)!=sizeof(h)){fclose(f);return false;}
    if(h.magic!=ART_MAGIC && h.magic!=ART_MAGIC_RLE){fclose(f);return false;}
    // 跨样式/换壁纸后先拒绝旧图，再由锁屏入口绘制当前选择；不多分配一帧。
    // Reject old art before reading pixels after a style/wallpaper change; the lock entry draws the current choice without another frame.
    if(h.rotation!=(uint32_t)epd_get_rotation()||h.style!=app_settings_lock_style()||h.wallpaper!=wallpaper_key()){fclose(f);return false;}
    bool ok=false;
    if(h.magic==ART_MAGIC){
        ok=fread(frame,1,FRAME_BYTES,f)==FRAME_BYTES&&fgetc(f)==EOF&&h.checksum==checksum(frame);
    }else{
        // RLE：读出载荷后解码回整帧再校验；解码失败或长度不符即拒绝，退回内建锁屏。
        // RLE: read the payload, decode back to the full frame, then verify; reject on decode failure or length mismatch and fall back to the built-in lock.
        long end=-1;
        if(fseek(f,0,SEEK_END)==0)end=ftell(f);
        if(end>(long)sizeof(h)){
            size_t payload_len=(size_t)end-(size_t)sizeof(h);
            if(payload_len>0 && payload_len<=FRAME_BYTES){
                uint8_t *payload=(uint8_t*)heap_caps_malloc(payload_len,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
                if(payload && fseek(f,sizeof(h),SEEK_SET)==0 && fread(payload,1,payload_len,f)==payload_len)
                    ok=lock_art_decode(payload,payload_len,frame,FRAME_BYTES)&&fgetc(f)==EOF&&h.checksum==checksum(frame);
                if(payload)heap_caps_free(payload);
            }
        }
    }
    fclose(f);return ok;
}
bool lock_screen_save(const uint8_t *frame){
    if(!frame || app_settings_lock_style()==APP_LOCK_STYLE_CLOCK)return false;
    (void)mkdir(LOCK_SCREEN_CACHE_PARENT,0775);(void)mkdir(LOCK_SCREEN_CACHE_PARENT "/locks",0775);
    // 先尝试 RLE 压缩；压缩后不小于原帧或内存不足时退回原始整帧，两种格式共用同一校验。
    // Try RLE first; fall back to the raw frame when it does not shrink or memory is short. Both formats share one checksum.
    uint8_t *rle=NULL;size_t rle_len=0;
    if((rle=(uint8_t*)heap_caps_malloc(FRAME_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT))!=NULL){
        rle_len=lock_art_encode(frame,FRAME_BYTES,rle,FRAME_BYTES);
        if(rle_len==0 || rle_len>=FRAME_BYTES){heap_caps_free(rle);rle=NULL;}
    }
    uint32_t magic=rle?ART_MAGIC_RLE:ART_MAGIC;
    size_t payload_len=rle?rle_len:FRAME_BYTES;
    const uint8_t *payload=rle?rle:frame;
    FILE *f=fopen(LOCK_ART_PATH ".tmp","wb");if(!f){if(rle)heap_caps_free(rle);return false;}
    art_header_t h={.magic=magic,.rotation=(uint32_t)epd_get_rotation(),
        .style=app_settings_lock_style(),.checksum=checksum(frame),.wallpaper=app_settings_lock_style()==4?lock_calendar_frame_key():wallpaper_key()};
    bool ok=fwrite(&h,1,sizeof(h),f)==sizeof(h)&&fwrite(payload,1,payload_len,f)==payload_len&&fflush(f)==0;
    if(fclose(f))ok=false;
    // FatFs 的 rename 遇到同名目标返回 FR_EXIST，不会覆盖：先删旧图再改名，否则换样式后缓存永远不更新。
    // FatFs rename returns FR_EXIST instead of overwriting: drop the old art first or the cache never updates after a style change.
    if(ok){(void)remove(LOCK_ART_PATH);ok=rename(LOCK_ART_PATH ".tmp",LOCK_ART_PATH)==0;}
    if(!ok)(void)remove(LOCK_ART_PATH ".tmp");
    if(rle)heap_caps_free(rle);
    return ok;
}
static void restore_art(uint8_t *fb,const uint8_t *original){
    if(app_settings_lock_style()==APP_LOCK_STYLE_CLOCK)(void)lock_clock_draw(fb);
    else if(original)memcpy(fb,original,FRAME_BYTES);
    else if(!lock_screen_restore(fb)){memset(fb,255,FRAME_BYTES);(void)ui_builtin_image_draw(fb,UI_BUILTIN_IMAGE_LOCK);}
}
static bool present(EpdiyHighlevelState *hl,EpdRect area){
    epd_poweron();enum EpdDrawError result=display_refresh_area(hl, DISPLAY_REFRESH_DETAIL, area, DISPLAY_REFRESH_DEFAULT);
    guard_draw_result(hl,result);
    // 灰阶差分失败只重建同一密码画面，绝不进入未验证的页面。
    // On a display failure rebuild this same protected screen, never an unauthenticated page.
    if(result!=EPD_DRAW_SUCCESS){result=update_display_full(hl);guard_draw_result(hl,result);}
    return result==EPD_DRAW_SUCCESS;
}
static void present_input(EpdiyHighlevelState *hl,EpdRect area){
    enum EpdDrawError result=display_refresh_area(hl, DISPLAY_REFRESH_FEEDBACK, area, DISPLAY_REFRESH_DEFAULT);
    guard_draw_result(hl,result);
    if(result!=EPD_DRAW_SUCCESS)present(hl,ui_pinpad_full());
}

void lock_screen_authenticate(EpdiyHighlevelState *hl,cst836u_handle_t touch,sc7a20h_handle_t acc,bool boot){
    if(!lock_pin_enabled())return;
    uint8_t *fb=epd_hl_get_framebuffer(hl);
    // 锁屏不是用户关蓝牙：保留自动重连目标，解锁后主循环起栈并连回。
    // Locking is not an explicit Bluetooth-off: keep the reconnect target so the main loop can
    // restart the stack and reconnect after unlock.
    (void)ble_pt_stop_for_sleep(2000);
    lock_screen_save(fb);
    const bool clock=app_settings_lock_style()==APP_LOCK_STYLE_CLOCK;
    uint8_t *original=!clock && heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)>FRAME_BYTES+1024u*1024u
        ?heap_caps_malloc(FRAME_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT):NULL;
    if(original)memcpy(original,fb,FRAME_BYTES);
    ui_pinpad_t pad={0};ui_pinpad_begin(&pad,fb,"输入密码");
    bool waiting=!boot;
    unsigned failures=0;int64_t retry_at=0;
    for(;;){
        if(waiting){
            restore_art(fb,original);bool painted=present(hl,ui_pinpad_full());
            if(clock)lock_clock_presented(painted);
            app_lock_wait_key_idle(800);epd_poweroff();
            // 定时关机失败回退原有锁屏等待及故障恢复；超时不能绕过密码验证。
            // A failed timed power-off falls back to existing locked wait/recovery; expiry cannot bypass PIN verification.
            app_lock_sleep_wait(hl,acc);
            // 浅睡期间日期可能变化；重建模糊底图，避免密码层恢复旧分钟。
            // Rebuild the frost from the current face after sleep instead of restoring an old minute.
            if(clock){(void)lock_clock_draw(fb);ui_pinpad_end(&pad);ui_pinpad_begin(&pad,fb,"输入密码");}
        }
        app_lock_wait_key_idle(800);
        ui_pinpad_reset(&pad,"输入密码","");
        if(esp_timer_get_time()/1000<retry_at){pad.blocked=true;snprintf(pad.notice,sizeof(pad.notice),"%s",ui_tr("请等待 10 秒后重试"));}
        // 直接推送完整密码画面一次，不再补刷第二段背景。/ Present the complete PIN screen once, without a second backdrop stage.
        ui_pinpad_paint(fb,&pad,ui_pinpad_full());present(hl,ui_pinpad_full());
        // 密码等待不是启动失败；待验证时保留一次性恢复，不提前开书。
        // Waiting for a PIN is not a failed boot; hold one-shot resume without opening the book.
        if(boot){pico_boot_ready();pico_boot_hold_resume();boot=false;}
        ui_gesture_t gesture={0};bool was_down=false,draining=true;
        app_touch_t latest={0};int64_t active_at=esp_timer_get_time()/1000,last_poll=active_at;
        bool cancel=false;
        while(!cancel){
            int64_t now=esp_timer_get_time()/1000;
            if(now-active_at>=30000){cancel=true;break;}
            if(now-last_poll>=40){last_poll=now;(void)device_power_poll();if(device_power_take_key_action(NULL)!=DEVICE_POWER_KEY_NONE){cancel=true;break;}}
            if(pad.blocked&&lock_pin_available()&&now>=retry_at){ui_pinpad_reset(&pad,NULL,"请重新输入");ui_pinpad_paint(fb,&pad,ui_pinpad_entry_area());present(hl,ui_pinpad_entry_area());}
            app_touch_t sample={0};esp_err_t error=s31_input_read_touch(touch,&sample);
            bool down=error==ESP_OK&&sample.touched;
            if (down) display_orientation_touch(&sample.x, &sample.y);
            if(draining){if(!down&&error==ESP_OK)draining=false;was_down=down;vTaskDelay(pdMS_TO_TICKS(5));continue;}
            if(down)latest=sample;else{latest.touched=false;latest.count=0;}
            app_ctx_t ctx={.now_ms=now,.touch=&latest,.pressed=down&&!was_down,.released=!down&&was_down,.consumed=error!=ESP_OK};
            ui_gesture_event_t event;
            if(ui_gesture_feed(&gesture,&ctx,&event)){
                active_at=now;EpdRect dirty;ui_pin_result_t r=ui_pinpad_handle(&pad,&event,&dirty);
                if(r==UI_PIN_CANCEL){cancel=true;break;}
                if(r!=UI_PIN_NONE){ui_pinpad_paint_input(fb,&pad);present_input(hl,dirty);}
                if(r==UI_PIN_COMPLETE){
                    bool verified=lock_pin_verify(pad.digits);
                    if(verified){ui_pinpad_end(&pad);free(original);device_power_drain_events();ble_pt_event_t e;while(ble_pt_pop_key(&e)){}ble_pt_raw_t raw;while(ble_pt_pop_raw(&raw)){}return;}
                    ui_pinpad_reset(&pad,NULL,"密码不正确，请重试");
                    if(++failures>=3){failures=0;retry_at=now+10000;pad.blocked=true;snprintf(pad.notice,sizeof(pad.notice),"%s",ui_tr("请等待 10 秒后重试"));}
                    ui_pinpad_paint(fb,&pad,ui_pinpad_entry_area());present(hl,ui_pinpad_entry_area());
                }
            }
            if(error==ESP_OK)was_down=down;
            vTaskDelay(pdMS_TO_TICKS(5));
        }
        ui_pinpad_reset(&pad,NULL,"");waiting=true;
    }
}
