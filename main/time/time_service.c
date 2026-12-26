/* SPDX-License-Identifier: Apache-2.0
 * 中文：PCF8563 离线走时；每六小时自动对时一次，已联网就复用现有承载，否则按网络设置短时联网。
 * 准入在 rc93 有界后台校准上补齐产品守卫：设置开关、电量门与失败冷却/开机上限
 * （判定复用 time_sync_policy.h，无硬件依赖，host 测试覆盖）。
 * English: PCF8563 keeps offline time; auto-calibrate every six hours, reusing an existing bearer
 * when online and briefly dialing through the selected network route when offline.
 * rc93's bounded background calibration gains the product guards: the settings switch, a battery
 * floor and failure cooldown/attempt caps (decisions reuse time_sync_policy.h, hardware-free and
 * covered by the host test).
 *
 * 冻结：外网承载由 network_service 统一选择，主循环独占 PMU 与 NVS 交接。
 * Frozen: network_service selects the external bearer; the main loop alone hands time to PMU/NVS.
 */
#include "time_service.h"
#include <stdatomic.h>
#include <stdint.h>
#include <time.h>
#include <sys/time.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "device_power.h"
#include "network_service.h"
#include "memory_peak.h"
#include "settings.h"
#include "wifi_transfer.h"
#include "time_sync_policy.h"

#define CLOCK_VALID_MIN 1704067200ULL
#define CLOCK_VALID_MAX 4102444799ULL
#define RTC_CHECK_US (30LL * 60 * 1000000)
#define RTC_CONFIRM_US (2LL * 1000000)
#define RTC_SLEW_LIMIT_SEC 10
#define CLOCK_RETRY_US (5LL * 60 * 1000000)
// 电量低于该百分比且未充电时不为对时开无线；油量表未知视为可以通过。
// Below this state of charge, and while not charging, keep the radio off; an unknown gauge passes.
#define CLOCK_MIN_BATTERY_PERCENT 10
static atomic_bool s_running;
static atomic_bool s_cancel_requested, s_manual_network_done;
static bool s_manual_job, s_manual_result_ready;
static esp_err_t s_manual_network_error;
static app_time_sync_result_t s_manual_result;
static bool s_loaded;
static uint64_t s_last_sync;
static int64_t s_next_attempt_us = 15000000;
// 失败冷却与开机尝试上限共用我方策略头；时钟无效时只有首次尝试没有冷却依据。
// Failure cooldown and the per-boot attempt cap share our policy header; with an invalid clock
// there is no cooldown basis, so only a first attempt is allowed.
static unsigned s_boot_attempts;

// 主循环独占，两次采样之间仍可处理输入，不另设任务或唤醒源。
// Main-loop only. Process input between samples without another task or wake source.
static int64_t s_rtc_sample_us;
static uint32_t s_candidate_utc;
static time_t s_candidate_wall;

static void schedule_rtc_check(void) {
    s_candidate_utc = 0;
    s_rtc_sample_us = esp_timer_get_time();
}

static bool valid_utc(int64_t utc) {
    return utc >= (int64_t)CLOCK_VALID_MIN && utc <= (int64_t)CLOCK_VALID_MAX;
}

static bool set_wall_time(uint32_t utc) {
    const struct timeval tv = {.tv_sec = (time_t)utc};
    return settimeofday(&tv, NULL) == 0;
}

// PCF8563 只能读到整秒。相邻两秒可能只是采样跨秒，保留系统的亚秒精度。
// Adjacent calendar seconds can straddle a tick. Preserve the system clock's fractional seconds.
static bool needs_correction(time_t wall, uint32_t utc) {
    return !valid_utc(wall) || wall < (time_t)utc - 1 || wall > (time_t)utc + 1;
}

bool app_time_service_restore_rtc(void) {
    schedule_rtc_check();
    uint32_t utc;
    // 唤醒时总线传输失败只重试一次。掉电标志或非法日期仍直接回退。
    // Retry one transient bus failure on wake. Reject voltage loss and malformed dates immediately.
    esp_err_t err = device_power_read_rtc(&utc);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) err = device_power_read_rtc(&utc);
    if (err != ESP_OK || !valid_utc(utc)) return false;
    return needs_correction(time(NULL), utc) && set_wall_time(utc);
}

static void check_awake_rtc(int64_t now_us) {
    const int64_t elapsed_us = now_us - s_rtc_sample_us;
    if (elapsed_us < (s_candidate_utc ? RTC_CONFIRM_US : RTC_CHECK_US)) return;
    // 网页可并发设置系统时间，传书服务退出后再检查。/ Avoid racing browser edits while the file server is active.
    wifi_transfer_status_t transfer;
    wifi_transfer_get_status(&transfer);
    if (transfer.owns_radio && !transfer.network_only) {
        schedule_rtc_check();
        return;
    }
    uint32_t utc;
    if (device_power_read_rtc(&utc) != ESP_OK || !valid_utc(utc)) {
        schedule_rtc_check();
        return;
    }
    const time_t wall = time(NULL);
    if (!needs_correction(wall, utc)) {
        schedule_rtc_check();
        return;
    }
    if (!s_candidate_utc) {
        s_candidate_utc = utc;
        s_candidate_wall = wall;
        s_rtc_sample_us = now_us;
        return;
    }
    // 两个时钟均应随单调时间推进，拒绝停走、突跳或已被其他来源更改的样本。
    // Both clocks must track monotonic elapsed time. Reject stalls, jumps and intervening edits.
    const int64_t elapsed = elapsed_us / 1000000;
    const int64_t rtc_step = (int64_t)utc - s_candidate_utc;
    const int64_t wall_step = wall - s_candidate_wall;
    schedule_rtc_check();
    if (rtc_step < elapsed - 1 || rtc_step > elapsed + 1 ||
        wall_step < elapsed - 1 || wall_step > elapsed + 1) return;
    const int64_t delta = (int64_t)utc - wall;
    if (valid_utc(wall) && delta >= -RTC_SLEW_LIMIT_SEC && delta <= RTC_SLEW_LIMIT_SEC) {
        // 小偏差渐进修正，避免阅读中时间倒退。/ Slew small offsets to avoid backward steps while reading.
        const struct timeval offset = {.tv_sec = (time_t)delta};
        (void)adjtime(&offset, NULL);
    } else {
        (void)set_wall_time(utc);
    }
}

esp_err_t app_time_service_save_rtc(uint32_t utc_seconds) {
    if (!valid_utc(utc_seconds)) return ESP_ERR_INVALID_ARG;
    schedule_rtc_check();
    return device_power_write_rtc_verified(utc_seconds);
}

// 交接可能晚于网络响应，取交接时的秒数。/ Sample at handoff to include network teardown.
static esp_err_t write_calibrated_time(uint32_t *utc) {
    const time_t now = time(NULL);
    if (!valid_utc(now)) return ESP_ERR_INVALID_STATE;
    if (utc) *utc = (uint32_t)now;
    return app_time_service_save_rtc((uint32_t)now);
}

static bool clock_cancelled(void) { return atomic_load(&s_cancel_requested); }

static void clock_worker(void *arg) {
    // 进 worker 后栈已存在；先交还创建额度，再申请无线阶段，避免自冲突。
    // The worker stack is now live; finish creation before requesting the radio phase.
    memory_peak_finish((memory_peak_token_t)(uintptr_t)arg);
    uint32_t utc = 0;
    const bool manual = s_manual_job;
    esp_err_t err = clock_cancelled() ? ESP_ERR_INVALID_STATE : network_service_sync_time(&utc, !manual, clock_cancelled);
    if (manual) {
        s_manual_network_error = err;
        atomic_store(&s_manual_network_done, true);
    } else {
        ESP_LOGI("clock", "background calibration: %s", esp_err_to_name(err));
    }
    atomic_store(&s_running, false);
    vTaskDelete(NULL);
}

bool app_time_service_busy(void) { return atomic_load(&s_running); }

static esp_err_t start_clock_worker(bool manual) {
    if (app_time_service_busy()) return MEMORY_PEAK_BUSY;
    memory_peak_token_t peak;
    esp_err_t err = memory_peak_try_begin(MEMORY_PEAK_WIFI_TIME, &peak);
    if (err != ESP_OK) return err;
    err = memory_peak_check((memory_peak_heap_t){.internal_free = 6144, .internal_block = 6144});
    if (err == ESP_OK) {
        s_manual_job = manual;
        atomic_store(&s_cancel_requested, false);
        atomic_store(&s_running, true);
        // 仅在对时期间保留任务栈。/ Retain a task stack only during calibration.
        if (xTaskCreate(clock_worker, "rtc_sync", 6144, (void *)(uintptr_t)peak, 1, NULL) == pdPASS) return ESP_OK;
        atomic_store(&s_running, false);
        err = ESP_ERR_NO_MEM;
    }
    memory_peak_finish(peak);
    return err;
}

void app_time_service_cancel(void) {
    if (app_time_service_busy()) {
        atomic_store(&s_cancel_requested, true);
        // 让组件内 100 ms 分片的 SNTP 等待感知取消；worker 收尾后自行清 running。
        // The component's 100 ms sliced SNTP wait notices the cancel; the worker clears running.
        network_service_cancel_time_sync();
    }
}

void app_time_service_note_success(uint32_t utc_seconds) {
    if (!app_time_sync_clock_valid(utc_seconds)) return;
    // 手动/升级页成功也算本轮已校准：同步组件持久化记录并清开机重试预算。
    // A manual or updater success counts for this cycle: mirror the component record and clear
    // the per-boot retry budget.
    s_last_sync = utc_seconds;
    s_boot_attempts = 0;
    s_next_attempt_us = esp_timer_get_time() + CLOCK_RETRY_US;
    // 设置页「上次对时」读这条设置记录，判定仍用上面的 last_ntp。
    // The settings page reads this record for "last sync"; decisions still use last_ntp above.
    app_settings_set_time_sync_last(utc_seconds);
    nvs_handle_t handle;
    if (nvs_open("kiiko_clock", NVS_READWRITE, &handle) == ESP_OK) {
        if (nvs_set_u64(handle, "last_ntp", s_last_sync) == ESP_OK) (void)nvs_commit(handle);
        nvs_close(handle);
    }
}

static void finish_manual_sync(void) {
    if (!atomic_exchange(&s_manual_network_done, false)) return;
    uint32_t utc = 0;
    network_status_t network = {0};
    network_service_get_status(&network);
    esp_err_t err = s_manual_network_error;
    bool network_time_received = err == ESP_OK;
    if (network_time_received) {
        err = write_calibrated_time(&utc);
        // 手动对时也算一次成功，后台对时不必再联网重复。
        // A manual sync counts as a success, so background sync need not go online again.
        if (err == ESP_OK) app_time_service_note_success(utc);
    }
    ESP_LOGI("device_settings", "time sync network=%d ready=%d utc=%lu result=%s",
             network.active_bearer, network.wifi_ready || network.cellular_ready,
             (unsigned long)utc, esp_err_to_name(err));
    s_manual_result = (app_time_sync_result_t){.error = err, .network_time_received = network_time_received};
    s_manual_result_ready = true;
}

esp_err_t app_time_service_start_manual(void) {
    finish_manual_sync();
    esp_err_t err = start_clock_worker(true);
    if (err == ESP_OK) s_manual_result_ready = false;
    return err;
}

bool app_time_service_take_manual_result(app_time_sync_result_t *out) {
    if (!out) return false;
    finish_manual_sync();
    if (!s_manual_result_ready) return false;
    *out = s_manual_result;
    s_manual_result_ready = false;
    return true;
}

void app_time_service_flush_pending(void) {
    finish_manual_sync();
    uint32_t received;
    const bool network = network_service_take_time_sync(&received);
    const bool browser = wifi_transfer_take_clock_set();
    if (!network && !browser) return;
    // 网络已经校准系统，RTC 写失败也不重开无线。网页设置不计作网络对时。
    // An RTC write failure must not restart the radio after a real sync. Browser edits never count as NTP.
    (void)write_calibrated_time(NULL);
    if (network && received != s_last_sync) app_time_service_note_success(received);
}

void app_time_service_poll(bool idle) {
    if (!idle) return;
    if (!s_loaded) {
        nvs_handle_t handle;
        if (nvs_open("kiiko_clock", NVS_READONLY, &handle) == ESP_OK) {
            if (nvs_get_u64(handle, "last_ntp", &s_last_sync) != ESP_OK) s_last_sync = 0;
            nvs_close(handle);
        }
        if (s_last_sync < CLOCK_VALID_MIN || s_last_sync > CLOCK_VALID_MAX) s_last_sync = 0;
        s_loaded = true;
    }
    if (app_time_service_busy()) return;
    app_time_service_flush_pending();
    const int64_t monotonic = esp_timer_get_time();
    check_awake_rtc(monotonic);
    if (monotonic < s_next_attempt_us) return;
    // 用户开关优先；关着就不做任何后台联网，也不推进尝试预算。
    // The user switch wins: while off there is no background networking and no attempt budgeting.
    if (!app_settings_auto_time_sync()) return;
    time_t now = time(NULL);
    // 节奏固定 6 小时：network_service 会复用当前承载，或按路由短时建立它。
    // Keep the six-hour cadence; network_service reuses the active bearer or starts the selected one.
    // 记录比时钟超前（时钟被调回）按刚校准处理，避免追赶式联网；时钟无效只允许开机首试。
    // 重试节奏由 next_attempt_us（5 分钟，单调时钟）与开机上限承担；持久化的 tsync_try
    // 只做记录，读回来会破坏测试锁定的 6 小时节奏。
    // A record ahead of the clock (clock moved back) counts as fresh to avoid catch-up storms;
    // with an invalid clock only the first boot attempt is allowed. Retry rhythm comes from
    // next_attempt_us (5 minutes, monotonic) and the boot cap; the persisted tsync_try stays a
    // record only — reading it back would break the tested six-hour cadence.
    if (app_time_sync_clock_valid((uint32_t)now)) {
        if (!app_time_sync_due((uint32_t)now, (uint32_t)s_last_sync, 0)) return;
    } else if (s_boot_attempts != 0) {
        return;
    }
    if (s_boot_attempts >= APP_TIME_SYNC_ATTEMPTS_PER_BOOT) return;
    // 电量极低且未充电时不为了对时开无线。/ Low and unplugged: not worth a radio session.
    const pmu_snapshot_t *pmu = device_power_get();
    int percent = pmu_battery_percent(pmu);
    if (percent >= 0 && percent < CLOCK_MIN_BATTERY_PERCENT && !pmu_battery_charging(pmu)) return;
    s_next_attempt_us = monotonic + CLOCK_RETRY_US;
    const esp_err_t err = start_clock_worker(false);
    if (err != ESP_OK) {
        if (err == ESP_ERR_NO_MEM) ESP_LOGW("clock", "background calibration deferred: no task memory");
        return;
    }
    // 失败也要记预算：attempt 记在尝试开始，冷却由 next_attempt_us 与策略头共同兜底。
    // Failures budget too: the attempt is recorded at start, with cooldown from next_attempt_us
    // and the policy header as the backstop.
    ++s_boot_attempts;
    app_settings_set_time_sync_attempt(app_time_sync_clock_valid((uint32_t)now) ? (uint32_t)now : 0);
}
