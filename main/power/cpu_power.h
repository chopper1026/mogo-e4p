/*
 * 中文：ESP32-S31 运行态 CPU 动态频控（320 MHz <-> 53 MHz）。
 * 活跃期通过 esp_pm_configure({320, 320, false}) 全速运行，静置期通过
 * esp_pm_configure({53, 53, false}) 封顶在 53 MHz，避免 1000 Hz SysTick 将 rtos 锁
 * 反复拉回 320 MHz；进入显式锁屏浅睡前由 app_cpu_power_prepare_sleep() 恢复 CPU 保持区。
 * English: Runtime ESP32-S31 CPU dynamic frequency scaling (320 MHz <-> 53 MHz).
 * Caps frequency at {320, 320} while active and {53, 53} while idle so 1000 Hz SysTick
 * cannot bounce rtos locks back to 320 MHz; app_cpu_power_prepare_sleep() restores CPU
 * retention right before explicit lock-screen light sleep.
 */

#pragma once

#include "cpu_power_policy.h"

#ifdef __cplusplus
extern "C" {
#endif

#if defined(ESP_PLATFORM)
/// 初始化 320 <-> 53 MHz 动态降频并持有 BOOT 锁；同时保护锁屏浅睡 CPU 保持区。
/// Initialize 320 <-> 53 MHz DFS, hold the BOOT lock, and protect lock-sleep CPU retention.
void app_cpu_power_init(void);

/// 确认锁屏浅睡 CPU 断电保持区仍处于启用状态。
/// Ensure CPU power-down retention for explicit lock light sleep remains configured.
void app_cpu_power_ensure_sleep_retention(void);

/// 申请/释放指定工作域的 320 MHz 频控锁（可嵌套；释放可选延长活跃尾窗）。
/// Acquire/release a 320 MHz work hold (nestable; release may extend a tail hold window).
void app_cpu_power_work_acquire(app_cpu_work_t work);
void app_cpu_power_work_release(app_cpu_work_t work, uint32_t tail_hold_ms);

/// 记录用户输入活动，同步拉升到 320 MHz 并续期活跃窗口（0 表示使用默认 APP_CPU_ACTIVE_HOLD_MS）。
/// Note user activity, boost synchronously to 320 MHz, and extend the active window (0 = default APP_CPU_ACTIVE_HOLD_MS).
void app_cpu_power_note_activity(uint32_t hold_ms);

/// 更新按压状态（触摸或实体键按住期间持续保持 320 MHz，抬手后延后降频）。
/// Update held-input state (keep 320 MHz while held and extend hold on release).
void app_cpu_power_set_input_held(bool held);

/// 锁屏浅睡前清除残留输入活跃窗口与定时器，避免浅睡期间残留高频锁。
/// Clear residual input hold/timer before entering lock light sleep.
void app_cpu_power_prepare_sleep(void);

/// 返回当前硬件 CPU 频率（MHz）。/ Return the current hardware CPU frequency in MHz.
int app_cpu_power_current_mhz(void);
#else
static inline void app_cpu_power_init(void) {}
static inline void app_cpu_power_ensure_sleep_retention(void) {}
static inline void app_cpu_power_work_acquire(app_cpu_work_t work) { (void)work; }
static inline void app_cpu_power_work_release(app_cpu_work_t work, uint32_t tail_hold_ms) {
    (void)work; (void)tail_hold_ms;
}
static inline void app_cpu_power_note_activity(uint32_t hold_ms) { (void)hold_ms; }
static inline void app_cpu_power_set_input_held(bool held) { (void)held; }
static inline void app_cpu_power_prepare_sleep(void) {}
static inline int app_cpu_power_current_mhz(void) { return 320; }
#endif

#ifdef __cplusplus
}
#endif
