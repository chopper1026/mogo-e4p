#!/usr/bin/env python3
"""中文：真实 RTC 恢复、后台校准与 SNTP 所有权回归。/ English: Actual RTC restore, scheduler and SNTP ownership regressions.
SPDX-License-Identifier: Apache-2.0
"""
from pathlib import Path
import subprocess, tempfile
from home_cover_cache_host_test import function
root=Path(__file__).resolve().parents[1]
common=r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include <time.h>
#include <sys/time.h>
#define ESP_OK 0
#define ESP_FAIL 1
#define ESP_ERR_INVALID_STATE 2
#define ESP_ERR_INVALID_ARG 3
#define ESP_ERR_TIMEOUT 4
#define ESP_ERR_INVALID_RESPONSE 5
#define ESP_ERR_NOT_FOUND 6
#define pdMS_TO_TICKS(ms) (ms)
#define pdPASS 1
#define NVS_READONLY 0
#define NVS_READWRITE 1
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define portENTER_CRITICAL(...) ((void)0)
#define portEXIT_CRITICAL(...) ((void)0)
typedef int esp_err_t;
static int64_t mono;
static time_t wall=1800000000;
static int64_t esp_timer_get_time(void){return mono;}
static time_t test_time(void){return wall;}
#define time(...) test_time()
static void vTaskDelay(int ms){mono+=(int64_t)ms*1000;}
'''
scheduler=common+r'''
#include "memory_peak.h"
#define ESP_ERR_NO_MEM 0x101
typedef int nvs_handle_t;
enum {WIFI_TRANSFER_STOPPED,WIFI_TRANSFER_STARTING,WIFI_TRANSFER_READY,WIFI_TRANSFER_UPLOADING,WIFI_TRANSFER_ERROR};
enum {WIFI_TRANSFER_MODE_AP,WIFI_TRANSFER_MODE_STA};
typedef struct {int state,mode;bool network_ready,network_only,owns_radio;} wifi_transfer_status_t;
static wifi_transfer_status_t network;
typedef struct {
 bool cellular_capability_known,cellular_capable,cellular_enabled,cellular_ready;
 int cellular_signal; unsigned char cellular_state; char cellular_detail[96];
 bool wifi_enabled,wifi_ready; int route,auto_priority,active_bearer;
} network_status_t;
static void network_service_get_status(network_status_t *out){
 memset(out,0,sizeof(*out)); out->wifi_ready=network.network_ready; out->active_bearer=1;
}
static uint64_t stored;
static uint32_t pending;
static int jobs,task_ok=1,pmu_syncs,saves,worker_result,credential_reads;
static bool creds=true;
static void (*job)(void *);
static bool manual_trace;
static char manual_events[32];
static unsigned manual_event_count;
static void event(char c){if(manual_trace){assert(manual_event_count+1<sizeof(manual_events));manual_events[manual_event_count++]=c;manual_events[manual_event_count]=0;}}
static int nvs_open(const char *ns,int mode,int *h){event('O');(void)mode;assert(!strcmp(ns,"kiiko_clock"));*h=1;return ESP_OK;}
static int nvs_get_u64(int h,const char *k,uint64_t *v){(void)h;(void)k;*v=stored;return ESP_OK;}
static int nvs_set_u64(int h,const char *k,uint64_t v){(void)h;(void)k;event('V');stored=v;++saves;return ESP_OK;}
static int nvs_commit(int h){event('C');(void)h;return ESP_OK;}
static void nvs_close(int h){event('X');(void)h;}
static bool wifi_transfer_cancel_time_sync(void){return true;}
static bool wifi_transfer_take_time_sync(uint32_t *v){*v=pending;pending=0;return *v!=0;}
static void wifi_transfer_get_status(wifi_transfer_status_t *s){event('S');*s=network;}
static int wifi_transfer_get_saved_wifi(char *s,bool *b){*s=0;++credential_reads;*b=creds;return ESP_OK;}
static int wifi_transfer_sync_time_auto(uint32_t *v){*v=wall;if(!worker_result)pending=wall;return worker_result;}
static int wifi_transfer_sync_time(uint32_t *v);
static int network_service_sync_time(uint32_t *v,bool automatic,bool (*cancelled)(void)){
 assert(cancelled && !cancelled());
 if (!automatic) return wifi_transfer_sync_time(v);
 if (network.mode == WIFI_TRANSFER_MODE_AP) return ESP_ERR_INVALID_STATE;
 if (network.state == WIFI_TRANSFER_STOPPED) {
  char ssid[33]; bool configured = false;
  if (wifi_transfer_get_saved_wifi(ssid, &configured) != ESP_OK || !configured)
   return ESP_ERR_NOT_FOUND;
 }
 return wifi_transfer_sync_time_auto(v);
}
static void network_service_cancel_time_sync(void){}
static bool network_service_take_time_sync(uint32_t *v){return wifi_transfer_take_time_sync(v);}
static int manual_error,write_error,read_error,pmu_offset;
static uint32_t written_utc;
static int wifi_transfer_sync_time(uint32_t *v){event('N');*v=(uint32_t)wall-13;wall+=3;return manual_error;}
static uint32_t rtc;
static int rtc_error,rtc_reads,adjustments,set_error,slew;
static bool s_browser_clock_pending,s_rtc_write_failed,s_ready=true,s_rtc=true;
static int rtc_write(time_t value){
 ++pmu_syncs;event('W');assert(value==wall);written_utc=(uint32_t)value;
 s_rtc_write_failed=write_error!=ESP_OK;
 if(!write_error)rtc=(uint32_t)(value+pmu_offset);
 return write_error;
}
static esp_err_t device_power_read_rtc(uint32_t *out){
 ++rtc_reads;event('R');*out=rtc;
 if(s_rtc_write_failed)return ESP_ERR_INVALID_STATE;
 if(read_error)return read_error;
 if(rtc_error==ESP_ERR_TIMEOUT&&rtc_reads>1)return ESP_OK;
 return rtc_error;
}
static int slew_clock(const struct timeval *offset,void *previous){
 assert(!previous&&!offset->tv_usec&&!slew);slew=(int)offset->tv_sec;return 0;
}
#define adjtime slew_clock
static int adjust_clock(const struct timeval *tv,void *zone){
 assert(!zone&&!tv->tv_usec);
 if(set_error)return -1;
 wall=tv->tv_sec;++adjustments;return 0;
}
#define settimeofday adjust_clock
static int xTaskCreate(void (*fn)(void*),const char *n,int stack,void *arg,int pri,void *handle){
 (void)n;(void)arg;(void)handle;assert(stack==6144&&pri==1);job=fn;if(task_ok)++jobs;return task_ok;
}
static void vTaskDelete(void *t){(void)t;}
static bool s_auto=true;static uint32_t s_try;
static uint32_t s_last_record;static int record_saves;
static bool app_settings_auto_time_sync(void){return s_auto;}
static uint32_t app_settings_time_sync_attempt(void){return s_try;}
static void app_settings_set_time_sync_attempt(uint32_t t){s_try=t;}
static void app_settings_set_time_sync_last(uint32_t t){event('L');s_last_record=t;++record_saves;}
typedef struct {uint32_t unix_sec;bool time_synced;} pmu_snapshot_t;
static pmu_snapshot_t the_pmu;
static const pmu_snapshot_t *device_power_get(void){event('P');return &the_pmu;}
static int pmu_battery_percent(const pmu_snapshot_t *p){(void)p;return 80;}
static bool pmu_battery_charging(const pmu_snapshot_t *p){(void)p;return false;}
'''
scheduler+=function('device_power_write_rtc_verified',root/'components/device_power/device_power_metalio.c')+'\n'
scheduler+=function('wifi_transfer_take_clock_set',root/'components/wifi_transfer/wifi_transfer.c')+'\n'
scheduler+='\n'.join(x for x in (root/'main/time/time_service.h').read_text().splitlines() if not x.startswith(('#include','#pragma once')))+'\n'
scheduler+=__import__('pathlib').Path(root/'main/time/time_sync_policy.h').read_text().replace('#pragma once','')+'\n'+'\n'.join(x for x in (root/'main/time/time_service.c').read_text().splitlines() if not x.startswith('#include'))
scheduler+=r'''
static void reset(void){
 s_auto=true;s_rtc_write_failed=false;rtc_error=rtc_reads=adjustments=slew=0;
 s_candidate_utc=0;s_rtc_sample_us=0;s_browser_clock_pending=false;
 manual_trace=false;manual_event_count=0;manual_events[0]=0;
 manual_error=write_error=read_error=pmu_offset=0;written_utc=0;
 s_manual_result_ready=false;atomic_store(&s_manual_network_done,false);
 s_loaded=false;s_last_sync=0;s_next_attempt_us=15000000;s_boot_attempts=0;atomic_store(&s_running,false);
 stored=pending=jobs=pmu_syncs=saves=credential_reads=worker_result=record_saves=0;s_last_record=0;task_ok=1;creds=true;mono=15000000;
 network=(wifi_transfer_status_t){WIFI_TRANSFER_STOPPED,WIFI_TRANSFER_MODE_STA,false,false,false};
}
static app_time_sync_result_t complete_manual(void){
 app_time_sync_result_t r;
 assert(app_time_service_start_manual()==ESP_OK&&app_time_service_busy());
 assert(!app_time_service_take_manual_result(&r)&&!manual_event_count);
 assert(app_time_service_start_manual()==MEMORY_PEAK_BUSY&&jobs==1);
 job(NULL);assert(!app_time_service_busy()&&!record_saves&&!written_utc&&!strcmp(manual_events,"N"));
 assert(app_time_service_take_manual_result(&r));
 app_time_sync_result_t unused;assert(!app_time_service_take_manual_result(&unused));
 return r;
}
static void awake_checks(void){
 // 关闭无线校时后，空闲读 RTC 仍工作，采样之间无需阻塞或主动唤醒。
 // Offline checks still run with auto-sync disabled. Neither block nor wake between samples.
 for(int delta=-11;delta<=11;++delta){
  reset();s_auto=false;wall=1800000000;rtc=(uint32_t)(wall+delta);
  mono=1800000000LL-1;app_time_service_poll(true);assert(!rtc_reads);
  ++mono;app_time_service_poll(false);assert(!rtc_reads);
  app_time_service_poll(true);assert(rtc_reads==1&&!adjustments&&!slew);
  mono+=1999999;app_time_service_poll(true);assert(rtc_reads==1);
  ++mono;rtc+=2;wall+=2;app_time_service_poll(true);
  if(delta>=-1&&delta<=1)assert(rtc_reads==1&&!adjustments&&!slew);
  else if(delta>=-10&&delta<=10)assert(rtc_reads==2&&slew==delta&&!adjustments);
  else assert(rtc_reads==2&&!slew&&adjustments==1&&wall==rtc);
  assert(!pmu_syncs&&!jobs&&!saves);
 }
 for(int fault=0;fault<5;++fault){
  reset();s_auto=false;wall=1800000000;rtc=wall+70;
  mono=RTC_CHECK_US;app_time_service_poll(true);
  mono+=3000000;wall+=3;
  if(fault!=0)rtc+=3;
  if(fault==1)rtc+=90;
  if(fault==2)wall-=90;
  if(fault==3)rtc_error=ESP_FAIL;
  if(fault==4)rtc=1704067199;
  app_time_service_poll(true);app_time_service_poll(true);
  assert(rtc_reads==2&&!adjustments&&!slew&&!saves&&!jobs);
 }
 reset();s_auto=false;wall=0;rtc=1800000000;mono=RTC_CHECK_US;
 app_time_service_poll(true);mono+=3000000;wall+=3;rtc+=3;app_time_service_poll(true);
 assert(wall==rtc&&adjustments==1);
 reset();s_auto=false;mono=RTC_CHECK_US;rtc=wall+10;
 atomic_store(&s_running,true);app_time_service_poll(true);assert(!rtc_reads);
 atomic_store(&s_running,false);app_time_service_poll(true);assert(rtc_reads==1);
 mono+=RTC_CONFIRM_US;wall+=2;rtc+=2;s_browser_clock_pending=true;app_time_service_poll(true);
 assert(!adjustments&&!slew&&rtc==wall&&pmu_syncs==1&&!saves&&!s_candidate_utc);
 mono+=RTC_CHECK_US;network.state=WIFI_TRANSFER_READY;network.owns_radio=true;app_time_service_poll(true);
 assert(rtc_reads==2);
 mono+=RTC_CHECK_US;network.network_only=true;app_time_service_poll(true);assert(rtc_reads==3);
 mono+=RTC_CHECK_US;network.network_only=false;network.owns_radio=false;network.state=WIFI_TRANSFER_ERROR;
 app_time_service_poll(true);assert(rtc_reads==4);
 reset();s_auto=false;mono=RTC_CHECK_US;rtc=wall+10;app_time_service_poll(true);
 assert(s_candidate_utc);rtc=wall;assert(!app_time_service_restore_rtc());
 assert(!s_candidate_utc&&s_rtc_sample_us==mono);
 puts("PASS: awake RTC cadence, confirmation, slew, steps, stale samples and clock handoffs");
}
int main(void){
 awake_checks();
 // 模拟一整天的多次浅睡及软复位，不能把主控误差带回独立时钟。
 // Simulate repeated sleep and warm resets over a day. Host drift must never reach the RTC.
 reset();rtc=1800000000;wall=0;
 assert(app_time_service_restore_rtc()&&wall==rtc);
 for(int i=0;i<24;++i){
  wall+=3610;rtc+=3600;
  assert(app_time_service_restore_rtc()&&wall==rtc);
  app_time_service_flush_pending();
 }
 assert(!pmu_syncs&&!saves&&!jobs&&adjustments==25);
 wall-=240;assert(app_time_service_restore_rtc()&&wall==rtc);
 for(int delta=-1;delta<=1;++delta){
  wall=(time_t)rtc+delta;assert(!app_time_service_restore_rtc()&&wall==(time_t)rtc+delta);
 }
 wall=1800000000;rtc_error=ESP_FAIL;rtc_reads=0;
 assert(!app_time_service_restore_rtc()&&wall==1800000000&&rtc_reads==2);
 rtc_error=ESP_ERR_INVALID_STATE;rtc_reads=0;
 assert(!app_time_service_restore_rtc()&&wall==1800000000&&rtc_reads==1);
 rtc_error=ESP_ERR_TIMEOUT;rtc_reads=0;
 assert(app_time_service_restore_rtc()&&wall==rtc&&rtc_reads==2);
 wall=1800000000;
 rtc_error=0;rtc=1704067199;assert(!app_time_service_restore_rtc());
 rtc=4102444800u;assert(!app_time_service_restore_rtc()&&wall==1800000000);
 rtc=1704067200;set_error=1;assert(!app_time_service_restore_rtc()&&wall==1800000000);
 set_error=0;assert(app_time_service_restore_rtc()&&wall==rtc);
 rtc=4102444799u;assert(app_time_service_restore_rtc()&&wall==rtc);
 wall=1800000000;
 reset();s_browser_clock_pending=true;app_time_service_flush_pending();app_time_service_flush_pending();
 assert(!jobs&&pmu_syncs==1&&written_utc==wall&&!saves&&!record_saves);
 reset();pending=wall-10;app_time_service_flush_pending();app_time_service_flush_pending();
 assert(!jobs&&pmu_syncs==1&&written_utc==wall&&stored==(uint64_t)wall-10&&record_saves==1);
 reset();pending=wall;write_error=ESP_FAIL;app_time_service_flush_pending();
 assert(pmu_syncs==1&&saves==1&&record_saves==1);
 app_time_service_poll(true);assert(!jobs);
 reset();stored=wall+180;app_time_service_poll(true);assert(!jobs);
 reset();stored=wall+86401;app_time_service_poll(true);assert(jobs==1);
 puts("PASS: 24 simulated sleep cycles, bidirectional RTC recovery, invalid clocks, subsecond tolerance, pending browser and network edits");
 reset();app_time_service_poll(false);assert(!jobs&&!s_loaded);app_time_service_poll(true);assert(jobs==1);
 app_time_service_poll(true);assert(jobs==1);job(NULL);assert(!atomic_load(&s_running));
 app_time_service_poll(true);assert(pmu_syncs==1&&saves==1&&stored==(uint64_t)wall&&record_saves==1&&s_last_record==wall&&jobs==1);
 mono+=3600000000LL;wall+=3600;rtc+=3600;app_time_service_poll(true);assert(jobs==1); // one hour is not enough
 network=(wifi_transfer_status_t){WIFI_TRANSFER_READY,WIFI_TRANSFER_MODE_STA,true,true,true};
 app_time_service_poll(true);assert(jobs==1); // online does not shorten the cadence either
 mono+=18000LL*1000000;wall+=18000;rtc+=18000;app_time_service_poll(true);assert(jobs==2); // six hours, reusing the online link
 job(NULL);app_time_service_poll(true);assert(pmu_syncs==2&&record_saves==2&&s_last_record==wall);
 reset();stored=wall-21600;app_time_service_poll(true);assert(jobs==1); // overdue offline
 reset();stored=wall-21599;app_time_service_poll(true);assert(!jobs);
 for(int state=1;state<=4;++state){
  reset();network.state=state;network.mode=WIFI_TRANSFER_MODE_AP;network.network_ready=true;
  app_time_service_poll(true);assert(jobs==1);job(NULL);assert(!atomic_load(&s_running));
 }
 reset();creds=false;app_time_service_poll(true);assert(jobs==1&&credential_reads==0);job(NULL);assert(!atomic_load(&s_running)&&credential_reads==1);app_time_service_poll(true);assert(credential_reads==1);
 reset();task_ok=0;app_time_service_poll(true);assert(!jobs&&!atomic_load(&s_running));
 task_ok=1;app_time_service_poll(true);assert(!jobs);mono+=CLOCK_RETRY_US;app_time_service_poll(true);assert(jobs==1);
 reset();worker_result=ESP_FAIL;app_time_service_poll(true);job(NULL);app_time_service_poll(true);assert(!pmu_syncs&&!saves&&jobs==1);
 pending=wall;app_time_service_poll(false);assert(pending);app_time_service_poll(true);assert(!pending&&pmu_syncs==1&&saves==1&&record_saves==1);
 reset();app_time_service_note_success(0);assert(!record_saves); // an invalid UTC cannot enter the record
 app_time_service_note_success(wall);assert(record_saves==1&&s_last_record==wall);
 // 保留部分成功、写入/回读顺序、十秒容差和当前主机秒数，不回写网络旧秒数。
 // Retain partial success, write/read ordering, ten-second tolerance and current host time rather than stale network seconds.
 for(int error=ESP_FAIL;error<=ESP_ERR_NOT_FOUND;++error){
  reset();manual_trace=true;manual_error=error;app_time_sync_result_t r=complete_manual();
  assert(r.error==error&&!r.network_time_received&&!record_saves&&!saves&&!written_utc&&!strcmp(manual_events,"N"));
 }
 reset();manual_trace=true;write_error=ESP_FAIL;app_time_sync_result_t r=complete_manual();
 assert(r.error==ESP_FAIL&&r.network_time_received&&!record_saves&&!saves&&!strcmp(manual_events,"NW"));
 reset();manual_trace=true;read_error=ESP_ERR_TIMEOUT;r=complete_manual();
 assert(r.error==ESP_ERR_TIMEOUT&&r.network_time_received&&!record_saves&&!saves&&!strcmp(manual_events,"NWRR")&&s_rtc_write_failed);
 for(int offset=-1;offset<=11;offset+=12){
  reset();manual_trace=true;pmu_offset=offset;
  r=complete_manual();assert(r.error==ESP_ERR_INVALID_RESPONSE&&r.network_time_received&&!record_saves&&!saves&&!strcmp(manual_events,"NWR"));
  assert(s_rtc_write_failed&&!app_time_service_restore_rtc()&&!adjustments);
 }
 for(int offset=0;offset<=10;offset+=10){
  reset();manual_trace=true;pmu_offset=offset;s_boot_attempts=3;r=complete_manual();
  assert(r.error==ESP_OK&&r.network_time_received&&record_saves==1&&saves==1&&s_last_record==(uint32_t)wall&&stored==(uint32_t)wall);
  assert(!s_boot_attempts&&s_next_attempt_us==mono+CLOCK_RETRY_US&&!strcmp(manual_events,"NWRLOVCX")&&!adjustments);
 }
 reset();task_ok=0;
 assert(app_time_service_start_manual()==ESP_ERR_NO_MEM&&!app_time_service_busy());
 reset();manual_trace=true;
 assert(app_time_service_start_manual()==ESP_OK);
 app_time_service_cancel();job(NULL);
 assert(app_time_service_take_manual_result(&r)&&r.error==ESP_ERR_INVALID_STATE&&!r.network_time_received&&!manual_event_count);
 reset();s_auto=false;assert(app_time_service_start_manual()==ESP_OK);job(NULL);
 assert(!record_saves&&!written_utc);
 app_time_service_poll(true);assert(record_saves==1&&written_utc==(uint32_t)wall);
 assert(app_time_service_take_manual_result(&r)&&r.error==ESP_OK);
 puts("PASS: manual sync preserves partial network success, fresh host seconds, PMU write/read validation and success-only NVS bookkeeping");
 puts("PASS: actual scheduler on a flat six-hour cadence (online link reused, offline dialed), the settings last-sync record refreshed on every success, idle gating, single temporary worker, AP/upload exclusion, no-credential/OOM/error backoff and real-sync-only PMU/NVS handoff");
}
'''
lease=common+r'''
static bool s_config_busy,s_time_active,s_time_automatic,s_time_cancel,s_stopping;
static uint32_t s_time_pending_utc;
enum {WIFI_TRANSFER_STOPPED,WIFI_TRANSFER_READY};
static struct {int state;} s_status;
static int impl_result,impl_calls,cancel_reads;
static bool cancel_time_sync(bool automatic_only){++cancel_reads;return !s_time_active||(!automatic_only||s_time_automatic);}
static esp_err_t sync_time_impl(uint32_t *utc){assert(s_time_active&&s_config_busy);++impl_calls;*utc=wall;return impl_result;}
static esp_err_t sync_time_online_impl(uint32_t *utc){return sync_time_impl(utc);}
'''+function('sync_time_run',root/'components/wifi_transfer/wifi_transfer.c')+r'''
int main(void){uint32_t utc;
 assert(sync_time_run(NULL,false,true,true)==ESP_ERR_INVALID_ARG);
 assert(sync_time_run(&utc,false,true,true)==ESP_OK&&impl_calls==1&&s_time_pending_utc==wall);
 assert(!s_time_active&&!s_config_busy);
 s_config_busy=true;assert(sync_time_run(&utc,false,true,true)==ESP_ERR_INVALID_STATE&&impl_calls==1);s_config_busy=false;
 s_time_active=true;assert(sync_time_run(&utc,true,true,true)==ESP_ERR_INVALID_STATE);assert(sync_time_run(&utc,false,false,true)==ESP_ERR_INVALID_STATE);s_time_active=false;
 s_time_pending_utc=0;impl_result=ESP_FAIL;assert(sync_time_run(&utc,true,false,true)==ESP_FAIL&&!s_time_pending_utc&&!s_time_active&&!s_config_busy);
 s_stopping=true;s_status.state=WIFI_TRANSFER_READY;assert(sync_time_run(&utc,false,true,true)==ESP_ERR_INVALID_STATE);
 s_status.state=WIFI_TRANSFER_STOPPED;assert(sync_time_run(&utc,false,true,true)==ESP_FAIL);
 s_stopping=false;impl_result=ESP_OK; s_time_pending_utc=0;
 assert(sync_time_run(&utc,true,true,false)==ESP_OK&&utc==wall&&!s_time_pending_utc);
 puts("PASS: SNTP/config share one admission lock; active operations cannot be reentered, failed work publishes no success, stopped network can calibrate");
}
'''
ntp=common+r'''
static bool s_time_cancel;
static int inits,deinits,waits,cancel_at,success_at,init_error;
typedef struct {int count;const char *servers[3];} esp_sntp_config_t;
#define ESP_SNTP_SERVER_LIST(...) {__VA_ARGS__}
#define ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(n,list) {.count=n,.servers=list}
static bool time_sync_cancelled(void){return s_time_cancel;}
static int esp_netif_sntp_init(esp_sntp_config_t *c){assert(c->count==3&&!strcmp(c->servers[0],"203.107.6.88"));++inits;return init_error;}
static int esp_netif_sntp_sync_wait(int ms){mono+=ms*1000;++waits;if(waits==cancel_at)s_time_cancel=true;return waits==success_at?ESP_OK:ESP_ERR_TIMEOUT;}
static void esp_netif_sntp_deinit(void){++deinits;}
'''+function('time_sync_ntp',root/'components/wifi_transfer/wifi_transfer.c')+r'''
static void reset(void){mono=0;s_time_cancel=false;inits=deinits=waits=cancel_at=success_at=init_error=0;}
int main(void){uint32_t utc=0;
 reset();success_at=2;assert(time_sync_ntp(&utc)==ESP_OK&&utc==wall&&inits==1&&deinits==1&&waits==2);
 reset();s_time_cancel=true;assert(time_sync_ntp(&utc)==ESP_ERR_INVALID_STATE&&!inits&&!deinits);
 reset();cancel_at=2;assert(time_sync_ntp(&utc)==ESP_ERR_INVALID_STATE&&deinits==1&&mono==200000);
 reset();assert(time_sync_ntp(&utc)==ESP_ERR_TIMEOUT&&deinits==1&&mono==20000000);
 reset();init_error=ESP_FAIL;assert(time_sync_ntp(&utc)==ESP_FAIL&&!deinits&&!waits);
 reset();success_at=1;wall=1;assert(time_sync_ntp(&utc)==ESP_ERR_INVALID_RESPONSE&&deinits==1);
 puts("PASS: actual SNTP helper has one init/deinit, valid UTC only,100ms cancellation checkpoints and20s bounded timeout; failed init never tears down an unowned singleton");
}
'''
with tempfile.TemporaryDirectory(prefix='kiiko-clock-test-',dir='/private/tmp') as folder:
 (Path(folder)/'esp_err.h').write_text('#pragma once\n')
 for name,unit in [('scheduler',scheduler),('lease',lease),('ntp',ntp)]:
  c=Path(folder)/(name+'.c');binary=Path(folder)/name;c.write_text(unit)
  subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wno-unused-variable','-g','-fsanitize=address,undefined','-I'+folder,str(c),'-o',str(binary)],check=True)
  subprocess.run([str(binary)],check=True)
