/*
 * SPDX-FileCopyrightText: 2026 mmmtex
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：S31 运行时电源管理实现。活动时 320 MHz，静止约 0.9 s 后 80 MHz；
 * 面板扫描/推屏期间由显示出口持推屏锁，回到最高主频。
 * 不启用自动浅睡：关 LCD、停 SD、断轨、降引脚由 sleep.c 的显式事务完成。
 *
 * English: S31 runtime power management. 320 MHz while active, 80 MHz after about 0.9 s
 * of quiet; panel scans and presentation hold the render lock and run at max frequency.
 * Automatic light sleep stays off: LCD off, SD parked, rails cut and pins held belong to
 * the explicit transaction in sleep.c.
 *
 * 本仓库自研：按 mogo S31 板级与上游 sleep.c 的显式事务实现，不含第三方代码。
 * Written in this repository for the mogo S31 board; contains no third-party code.
 *
 * 冻维：只调 CPU 主频，不动电源轨、VCOM、波形或睡眠策略。
 * Frozen: CPU frequency only; rails, VCOM, waveforms and sleep policy stay untouched.
 */

#include "power_policy.h"

#include "esp_log.h"
#include "sdkconfig.h"

#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
#include "esp_pm.h"
#endif

static const char *TAG = "power_policy";

// 空闲主频。80 MHz 是 S31 的可选档位；芯片/SDK 不接受时初始化会失败并保持原固定主频。
// Idle frequency. 80 MHz is a valid S31 step; if the chip/SDK rejects it the init fails
// and the previous fixed frequency stays in place.
#ifndef APP_POWER_IDLE_MHZ
#define APP_POWER_IDLE_MHZ 80
#endif

#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
static esp_pm_lock_handle_t s_active_lock;
static esp_pm_lock_handle_t s_render_lock;
static esp_pm_lock_handle_t s_usb_lock;
static bool s_ready;
static bool s_active_held;
static bool s_usb_held;
static unsigned s_render_depth;
#endif

void app_power_policy_usb_begin(void) {
#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
    if (!s_ready || s_usb_held) return;
    if (esp_pm_lock_acquire(s_usb_lock) == ESP_OK) s_usb_held = true;
#endif
}

void app_power_policy_usb_end(void) {
#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
    if (!s_ready || !s_usb_held) return;
    esp_pm_lock_release(s_usb_lock);
    s_usb_held = false;
#endif
}

bool app_power_policy_ready(void) {
#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
    return s_ready;
#else
    return false;
#endif
}

#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
// 锁建不起来时把频率钉死：PM 已生效却没有锁，面板会在空闲频率上扫描而欠载。
// Without our locks PM would scale anyway and the panel would scan at the idle frequency,
// so pin the frequency back to the fixed maximum instead.
static void pin_fixed_frequency(void) {
    const esp_pm_config_t fixed = {
        .max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
        .min_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
        .light_sleep_enable = false,
    };
    (void)esp_pm_configure(&fixed);
    ESP_LOGW(TAG, "PM locks unavailable; pinned to fixed %d MHz", CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ);
}
#endif

void app_power_policy_init(void) {
#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
    if (s_ready) return;
    const esp_pm_config_t config = {
        .max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
        .min_freq_mhz = APP_POWER_IDLE_MHZ,
        .light_sleep_enable = false,
    };
    esp_err_t err = esp_pm_configure(&config);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_pm_configure(%d..%d MHz): %s; keeping fixed %d MHz",
                 APP_POWER_IDLE_MHZ, CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
                 esp_err_to_name(err), CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ);
        return;
    }
    if (esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "ui_active", &s_active_lock) != ESP_OK ||
        esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "panel_render", &s_render_lock) != ESP_OK ||
        esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "usb_card", &s_usb_lock) != ESP_OK) {
        pin_fixed_frequency();
        return;
    }
    s_ready = true;
    // 开机首帧与界面装配都在最高主频上完成；第一次空闲轮次再释放。
    // The first frame and UI wiring run at max frequency; the first idle iteration releases it.
    app_power_policy_active();
    ESP_LOGI(TAG, "runtime PM %d..%d MHz, automatic light sleep off",
             APP_POWER_IDLE_MHZ, CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ);
#else
    ESP_LOGI(TAG, "PM disabled in sdkconfig; CPU stays at the fixed frequency");
#endif
}

void app_power_policy_active(void) {
#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
    if (!s_ready || s_active_held) return;
    if (esp_pm_lock_acquire(s_active_lock) == ESP_OK) s_active_held = true;
#endif
}

void app_power_policy_idle(void) {
#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
    if (!s_ready || !s_active_held) return;
    esp_pm_lock_release(s_active_lock);
    s_active_held = false;
#endif
}

void app_power_policy_render_begin(void) {
#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
    if (!s_ready) return;
    // 嵌套只计数，最外层持锁；显示出口的递归回退不会重入 esp_pm。
    // Nesting only counts; the outermost call holds the lock so recursive display fallbacks
    // never re-enter the lock.
    if (s_render_depth++ == 0) (void)esp_pm_lock_acquire(s_render_lock);
#endif
}

void app_power_policy_render_end(void) {
#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
    if (!s_ready || s_render_depth == 0) return;
    if (--s_render_depth == 0) esp_pm_lock_release(s_render_lock);
#endif
}
