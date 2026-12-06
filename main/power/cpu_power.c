/*
 * 中文：ESP32-S31 运行态 CPU 动态频控实现（320 MHz <-> 53 MHz）。
 * 锁顺序：本模块内部互斥锁为叶子锁，持锁期间不调用 I2C、显示、存储或业务回调。
 * English: Runtime ESP32-S31 CPU dynamic frequency scaling (320 MHz <-> 53 MHz).
 * Lock order: the internal mutex is a leaf lock; never call I2C, display, storage or app callbacks while held.
 */

#include "cpu_power.h"

#include "esp_log.h"
#include "esp_pm.h"
#include "esp_private/esp_clk.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdkconfig.h"
#if defined(CONFIG_PM_ESP_SLEEP_POWER_DOWN_CPU)
#include "esp_private/sleep_cpu.h"
#endif

#define TAG "cpu_power"
#define CPU_FREQ_HIGH_MHZ 320
#define CPU_FREQ_IDLE_MHZ 53

static StaticSemaphore_t s_mu_storage;
static SemaphoreHandle_t s_mu;
static cpu_power_policy_t s_policy;
static bool s_ready;
static bool s_high_held;
static bool s_sleep_retention_armed;
#if CONFIG_PM_ENABLE
static esp_timer_handle_t s_idle_timer;

static esp_err_t apply_cpu_freq_mhz(int mhz) {
    // 将 max/min 同时设为目标频点（同原厂 E4P），防止 FreeRTOS 1000 Hz SysTick
    // 借 rtos0/rtos1 锁在静置期把 CPU 每毫秒拉回 320 MHz。
    // Set both max and min to the target MHz (matching vendor E4P) so 1000 Hz SysTick
    // cannot bounce rtos0/rtos1 locks back to 320 MHz while idle.
    const esp_pm_config_t cfg = {
        .max_freq_mhz = mhz,
        .min_freq_mhz = mhz,
        .light_sleep_enable = false,
    };
    const esp_err_t err = esp_pm_configure(&cfg);
    // esp_pm_configure(light_sleep_enable=false) 会撤销 CPU 保持区；标记失效，待入睡前重建。
    // esp_pm_configure(light_sleep_enable=false) deinitializes CPU retention; mark disarmed until sleep prep.
    s_sleep_retention_armed = false;
    return err;
}
#endif

static void sync_locked(int64_t now_us) {
#if CONFIG_PM_ENABLE
    if (!s_ready) return;
    const bool want_high = cpu_power_policy_want_high(&s_policy, now_us);
    if (want_high != s_high_held) {
        const int target_mhz = want_high ? CPU_FREQ_HIGH_MHZ : CPU_FREQ_IDLE_MHZ;
        if (apply_cpu_freq_mhz(target_mhz) == ESP_OK) {
            s_high_held = want_high;
        }
    }
    if (s_idle_timer) {
        (void)esp_timer_stop(s_idle_timer);
        const int64_t remain_us = cpu_power_policy_next_deadline_us(&s_policy, now_us);
        if (remain_us > 0) {
            (void)esp_timer_start_once(s_idle_timer, (uint64_t)remain_us);
        }
    }
#else
    (void)now_us;
#endif
}

#if CONFIG_PM_ENABLE
static void idle_timer_cb(void *arg) {
    (void)arg;
    if (!s_mu) return;
    xSemaphoreTake(s_mu, portMAX_DELAY);
    sync_locked(esp_timer_get_time());
    xSemaphoreGive(s_mu);
}
#endif

static void ensure_sleep_retention_locked(void) {
#if defined(CONFIG_PM_ESP_SLEEP_POWER_DOWN_CPU)
    if (s_sleep_retention_armed) return;
    esp_err_t err = sleep_cpu_configure(true);
    if (err == ESP_OK) {
        s_sleep_retention_armed = true;
    } else {
        ESP_LOGW(TAG, "restore CPU light-sleep retention failed: %s", esp_err_to_name(err));
    }
#endif
}

void app_cpu_power_ensure_sleep_retention(void) {
    if (s_mu) xSemaphoreTake(s_mu, portMAX_DELAY);
    ensure_sleep_retention_locked();
    if (s_mu) xSemaphoreGive(s_mu);
}

void app_cpu_power_init(void) {
    if (s_mu == NULL) s_mu = xSemaphoreCreateMutexStatic(&s_mu_storage);
    xSemaphoreTake(s_mu, portMAX_DELAY);
    if (s_ready) {
        xSemaphoreGive(s_mu);
        return;
    }
    cpu_power_policy_init(&s_policy);
    (void)cpu_power_policy_work_acquire(&s_policy, APP_CPU_WORK_BOOT);
#if CONFIG_PM_ENABLE
    esp_err_t err = apply_cpu_freq_mhz(CPU_FREQ_HIGH_MHZ);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_pm_configure(%d/%d) failed: %s", CPU_FREQ_HIGH_MHZ, CPU_FREQ_IDLE_MHZ,
                 esp_err_to_name(err));
        xSemaphoreGive(s_mu);
        return;
    }
    // 首条配置日志输出后降噪，避免每次 320<->53 MHz 切换刷屏串口。
    // Quiet esp_pm info logs after boot so 320<->53 MHz switches do not spam serial.
    esp_log_level_set("pm", ESP_LOG_WARN);
    const esp_timer_create_args_t timer_args = {
        .callback = idle_timer_cb,
        .arg = NULL,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "cpu_idle",
        .skip_unhandled_events = true,
    };
    err = esp_timer_create(&timer_args, &s_idle_timer);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "idle timer create failed: %s", esp_err_to_name(err));
        s_idle_timer = NULL;
    }
    s_ready = true;
    s_high_held = true;
    sync_locked(esp_timer_get_time());
    ESP_LOGI(TAG, "DFS ready: %d <-> %d MHz cap (now=%d MHz)", CPU_FREQ_HIGH_MHZ, CPU_FREQ_IDLE_MHZ,
             app_cpu_power_current_mhz());
#else
    ESP_LOGW(TAG, "CONFIG_PM_ENABLE off; CPU fixed at %d MHz", app_cpu_power_current_mhz());
#endif
    xSemaphoreGive(s_mu);
}

void app_cpu_power_work_acquire(app_cpu_work_t work) {
    if (!s_mu) return;
    xSemaphoreTake(s_mu, portMAX_DELAY);
    if (cpu_power_policy_work_acquire(&s_policy, work)) {
        sync_locked(esp_timer_get_time());
    }
    xSemaphoreGive(s_mu);
}

void app_cpu_power_work_release(app_cpu_work_t work, uint32_t tail_hold_ms) {
    if (!s_mu) return;
    xSemaphoreTake(s_mu, portMAX_DELAY);
    const int64_t now = esp_timer_get_time();
    if (cpu_power_policy_work_release(&s_policy, work, now, tail_hold_ms)) {
        sync_locked(now);
    }
    xSemaphoreGive(s_mu);
}

void app_cpu_power_note_activity(uint32_t hold_ms) {
    if (!s_mu) return;
    xSemaphoreTake(s_mu, portMAX_DELAY);
    const int64_t now = esp_timer_get_time();
    cpu_power_policy_note_activity(&s_policy, now, hold_ms);
    sync_locked(now);
    xSemaphoreGive(s_mu);
}

void app_cpu_power_set_input_held(bool held) {
    if (!s_mu) return;
    xSemaphoreTake(s_mu, portMAX_DELAY);
    const int64_t now = esp_timer_get_time();
    cpu_power_policy_set_input_held(&s_policy, held, now, APP_CPU_ACTIVE_HOLD_MS);
    sync_locked(now);
    xSemaphoreGive(s_mu);
}

void app_cpu_power_prepare_sleep(void) {
    if (!s_mu) {
        ensure_sleep_retention_locked();
        return;
    }
    xSemaphoreTake(s_mu, portMAX_DELAY);
    cpu_power_policy_clear_activity(&s_policy);
    sync_locked(esp_timer_get_time());
    // 必须在锁内降频后立即重建 CPU 保持区，避免并发切频撤销保持区。
    // Rebuild CPU retention under the mutex right after dropping frequency so no concurrent switch can disarm it.
    ensure_sleep_retention_locked();
    xSemaphoreGive(s_mu);
}

int app_cpu_power_current_mhz(void) {
    return (int)(esp_clk_cpu_freq() / 1000000);
}
