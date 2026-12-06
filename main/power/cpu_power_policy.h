/*
 * 中文：运行态 CPU 频率仲裁纯策略层（320 MHz 活跃 / 53 MHz 静置）。
 * 不依赖 FreeRTOS 或 ESP-IDF，供真机包装层与宿主单元测试共用。
 * English: Pure runtime CPU frequency arbitration policy (320 MHz active / 53 MHz idle).
 * FreeRTOS- and IDF-independent so firmware and host unit tests share one implementation.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// 需要保持 320 MHz 的工作域。/ Work domains that require 320 MHz.
typedef enum {
    APP_CPU_WORK_BOOT = 0,  ///< 开机初始化阶段 / Startup initialization window
    APP_CPU_WORK_DISPLAY,   ///< 电子纸物理上电、扫描与恢复 / EPD power, scan and recovery
    APP_CPU_WORK_PREFETCH,  ///< 后台排版、预渲染与封面/字体准备 / Background layout, prefetch and asset prep
    APP_CPU_WORK_NETWORK,   ///< Wi-Fi 传书、OTA、天气、同步与蜂窝业务 / Networking, OTA, weather, sync and cellular
    APP_CPU_WORK_USB,       ///< USB 虚拟 U 盘 / USB mass storage
    APP_CPU_WORK_BLE_ACTIVE,///< 蓝牙扫描或建链阶段 / Active BLE scan or link bring-up
    APP_CPU_WORK_COUNT,
} app_cpu_work_t;

/// 默认用户输入后的高频保持时长（毫秒）；触摸/按键边沿可 <1 ms 立即升频，短尾窗足以覆盖双击与连点。
/// Default active hold window after user input (ms); IRQ edges boost in <1 ms, so a short tail covers double-taps.
#define APP_CPU_ACTIVE_HOLD_MS 400u

typedef struct {
    uint32_t work_refs[APP_CPU_WORK_COUNT]; ///< 各工作域嵌套引用计数 / Per-domain nested refcounts
    uint32_t total_work_refs;               ///< 全部工作域总引用数 / Total active work references
    bool input_held;                        ///< 触摸或实体键正处于按住状态 / Touch or key currently held
    int64_t active_until_us;                ///< 活跃保持窗口截止微秒时间戳 / Active hold deadline in us
} cpu_power_policy_t;

void cpu_power_policy_init(cpu_power_policy_t *policy);
bool cpu_power_policy_work_acquire(cpu_power_policy_t *policy, app_cpu_work_t work);
bool cpu_power_policy_work_release(cpu_power_policy_t *policy, app_cpu_work_t work,
                                   int64_t now_us, uint32_t tail_hold_ms);
void cpu_power_policy_note_activity(cpu_power_policy_t *policy, int64_t now_us, uint32_t hold_ms);
void cpu_power_policy_set_input_held(cpu_power_policy_t *policy, bool held,
                                     int64_t now_us, uint32_t hold_ms);
void cpu_power_policy_clear_activity(cpu_power_policy_t *policy);
bool cpu_power_policy_want_high(const cpu_power_policy_t *policy, int64_t now_us);
/// 返回距离可降频还需等待的微秒数；无需定时返回 0。/ Remaining us until idle drop; 0 if no timer is needed.
int64_t cpu_power_policy_next_deadline_us(const cpu_power_policy_t *policy, int64_t now_us);

#ifdef __cplusplus
}
#endif
