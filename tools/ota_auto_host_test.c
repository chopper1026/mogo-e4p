/* 中文：真实自动 OTA 调度的时间、联网门控和取消回归。
 * English: Real automatic OTA scheduling, network admission and cancellation regressions. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "../main/ota/ota_online.h"
#include "memory_peak.h"

enum { NVS_READONLY, NVS_READWRITE };
enum { WIFI_TRANSFER_STOPPED, WIFI_TRANSFER_READY, WIFI_TRANSFER_STARTING };
enum { WIFI_TRANSFER_MODE_AP, WIFI_TRANSFER_MODE_STA };
typedef int nvs_handle_t;
typedef struct { int state, mode; bool network_ready; } wifi_transfer_status_t;
typedef struct { int percent; bool charging; } pmu_snapshot_t;
static bool enabled, credentials, busy;
static esp_err_t start_error;
static int checks, cancels, saves, cancel_signals;
static uint64_t stored;
static int64_t mono;
static time_t wall;
static pmu_snapshot_t battery;
static wifi_transfer_status_t network;
static pico_update_status_t update;
static int64_t esp_timer_get_time(void) { return mono; }
static bool app_settings_auto_ota(void) { return enabled; }
static const pmu_snapshot_t *device_power_get(void) { return &battery; }
static int pmu_battery_percent(const pmu_snapshot_t *pmu) { return pmu->percent; }
static bool pmu_battery_charging(const pmu_snapshot_t *pmu) { return pmu->charging; }
static void wifi_transfer_get_status(wifi_transfer_status_t *out) { *out = network; }
static int wifi_transfer_get_saved_wifi(char *ssid, bool *saved) { ssid[0] = 0; *saved = credentials; return ESP_OK; }
static int nvs_open(const char *name, int mode, nvs_handle_t *h) { assert(!strcmp(name, "ota_auto")); (void)mode; *h = 1; return ESP_OK; }
static int nvs_get_u64(nvs_handle_t h, const char *key, uint64_t *out) { (void)h; assert(!strcmp(key, "last_try")); *out = stored; return ESP_OK; }
static int nvs_set_u64(nvs_handle_t h, const char *key, uint64_t value) { (void)h; assert(!strcmp(key, "last_try")); stored = value; ++saves; return ESP_OK; }
static int nvs_commit(nvs_handle_t h) { (void)h; return ESP_OK; }
static void nvs_close(nvs_handle_t h) { (void)h; }
bool pico_online_busy(void) { return busy; }
void pico_online_get_status(pico_update_status_t *out) { *out = update; }
esp_err_t pico_online_check_auto(void) { ++checks; if (start_error) return start_error; busy = true; update.state = PICO_UPDATE_CHECKING; return ESP_OK; }
void pico_online_request_cancel(void) { ++cancel_signals; }
void pico_online_cancel_join(void) { ++cancels; busy = false; update.state = PICO_UPDATE_CANCELLED; }
typedef enum { NETWORK_USE_TIME = 0, NETWORK_USE_WEATHER, NETWORK_USE_OTA } network_use_t;
// 补跑队列的宿主替身：只有升级这一路会被置位，其余保持关闭。
// Host stand-ins for the catch-up queue: only the update path can be armed here.
static bool test_catchup_wants, test_catchup_waiting;
static network_use_t test_catchup_use;
static int test_catchup_finish_count;
#ifdef ESP_PLATFORM
// 只有 ESP_PLATFORM 分支会调用这个开关；放在同一条条件里，避免未使用静态函数告警。
// Only the ESP_PLATFORM branch reads this switch, so it lives behind the same guard.
static bool network_service_auto_wifi_allowed(void) { return true; }
#endif
static bool network_service_catchup_wants(network_use_t use, bool can_run) {
    (void)can_run; test_catchup_use = use; return test_catchup_wants;
}
static bool network_service_catchup_waiting(void) { return test_catchup_waiting; }
static void network_service_catchup_note(network_use_t use, bool pending) { (void)use; (void)pending; }
static void network_service_catchup_finish(network_use_t use, bool got_valid) {
    (void)use; (void)got_valid; ++test_catchup_finish_count;
}
#define time(...) wall
#include "../main/ota/ota_auto.c"

static void reset(void) {
    s_loaded = s_checking = s_pending = s_attempted = s_cancelling = false;
    s_catchup_running = false; test_catchup_wants = test_catchup_waiting = false;
    test_catchup_use = NETWORK_USE_TIME; test_catchup_finish_count = 0;
    // note/waiting 只在 ESP_PLATFORM 分支被调用；在两条分支里都触达一次，避免未使用告警。
    // note/waiting are read only on the ESP_PLATFORM path; touch them once so neither build warns.
    network_service_catchup_note(NETWORK_USE_OTA, false);
    (void)network_service_catchup_waiting();
    s_last_attempt = 0; s_next_us = 15000000; s_attempt_us = 0;
    enabled = credentials = true; busy = false; start_error = ESP_OK;
    checks = cancels = saves = cancel_signals = 0; stored = 0; mono = 15000000; wall = 1800000000;
    battery = (pmu_snapshot_t){80, false}; network = (wifi_transfer_status_t){0};
    update = (pico_update_status_t){0};
}
static void finish(pico_update_state_t state) { busy = false; update.state = state; pico_ota_auto_poll(false); }
int main(void) {
    reset(); mono = 14999999; pico_ota_auto_poll(true); assert(!checks);
    mono = 15000000; pico_ota_auto_poll(false); assert(!checks);
    pico_ota_auto_poll(true); assert(checks == 1 && saves == 1 && stored == (uint64_t)wall);
    finish(PICO_UPDATE_AVAILABLE); assert(pico_ota_auto_pending());
    pico_ota_auto_acknowledge(); assert(!pico_ota_auto_pending());
    mono += AUTO_INTERVAL_US - 1; wall += AUTO_INTERVAL_S - 1; pico_ota_auto_poll(true); assert(checks == 1);
    ++mono; ++wall; pico_ota_auto_poll(true); assert(checks == 2);
    finish(PICO_UPDATE_LATEST); assert(!pico_ota_auto_pending());

    reset(); enabled = false; pico_ota_auto_poll(true); assert(!checks && !saves);
    enabled = true; credentials = false; pico_ota_auto_poll(true); assert(!checks);
    credentials = true; network.state = WIFI_TRANSFER_STARTING; pico_ota_auto_poll(true); assert(!checks);
    network = (wifi_transfer_status_t){WIFI_TRANSFER_READY, WIFI_TRANSFER_MODE_AP, true}; pico_ota_auto_poll(true); assert(!checks);
    network = (wifi_transfer_status_t){WIFI_TRANSFER_READY, WIFI_TRANSFER_MODE_STA, true}; credentials = false;
    battery.percent = 9; pico_ota_auto_poll(true); assert(!checks);
    battery.charging = true; pico_ota_auto_poll(true); assert(checks == 1);
    enabled = false; pico_ota_auto_poll(false);
    assert(cancel_signals == 1 && !cancels && busy && !pico_ota_auto_pending());
    pico_ota_auto_poll(false); assert(cancel_signals == 1);
    finish(PICO_UPDATE_AVAILABLE); assert(!pico_ota_auto_pending());
    enabled = true; pico_ota_auto_poll(true); assert(checks == 1);

    reset(); busy = true; pico_ota_auto_poll(true); pico_ota_auto_cancel(); assert(!checks && !cancels && busy);
    reset(); pico_ota_auto_poll(true); pico_ota_auto_cancel(); assert(cancels == 1 && !busy && !pico_ota_auto_pending());
    reset(); pico_ota_auto_poll(true); busy = false; update.state = PICO_UPDATE_AVAILABLE;
    pico_ota_auto_cancel(); assert(!cancels && pico_ota_auto_pending());

    reset(); start_error = MEMORY_PEAK_BUSY_OWNER_BASE + MEMORY_PEAK_WEATHER;
    pico_ota_auto_poll(true); assert(checks == 1 && !saves && !s_attempted);
    mono += AUTO_DEFER_US - 1; pico_ota_auto_poll(true); assert(checks == 1);
    ++mono; start_error = MEMORY_PEAK_FRAGMENT;
    pico_ota_auto_poll(true); assert(checks == 2 && !saves && !busy);
    mono += AUTO_DEFER_US; start_error = ESP_OK;
    pico_ota_auto_poll(true); assert(checks == 3 && saves == 1 && busy);
    pico_ota_auto_request_cancel(); assert(cancel_signals == 1 && !cancels && busy);
    pico_ota_auto_cancel(); assert(cancels == 1 && !busy);

    reset(); start_error = -1; pico_ota_auto_poll(true); assert(checks == 1 && saves == 1);
    for (int i = 0; i < 100; ++i) pico_ota_auto_poll(true);
    assert(checks == 1); mono += AUTO_INTERVAL_US; wall += AUTO_INTERVAL_S;
    pico_ota_auto_poll(true); assert(checks == 2);
    reset(); pico_ota_auto_poll(true); finish(PICO_UPDATE_FAILED); assert(!pico_ota_auto_pending());
    mono += AUTO_INTERVAL_US; wall += AUTO_INTERVAL_S; pico_ota_auto_poll(true); assert(checks == 2);

    reset(); stored = wall - AUTO_INTERVAL_S + 1; pico_ota_auto_poll(true); assert(!checks);
    ++wall; pico_ota_auto_poll(true); assert(checks == 1);
    reset(); stored = wall + 3600; pico_ota_auto_poll(true); assert(!checks && stored == (uint64_t)wall);
    wall += AUTO_INTERVAL_S; pico_ota_auto_poll(true); assert(checks == 1);
    reset(); wall = 0; pico_ota_auto_poll(true); finish(PICO_UPDATE_LATEST); assert(checks == 1 && !saves);
    mono += 60000000; wall = 1800000060; pico_ota_auto_poll(true); assert(checks == 1 && stored == 1800000000);
    puts("ota_auto: PASS (12h boundary, reboot, rollback, invalid time, switch, radio/battery gates, cancellation, silent failure)");
}
