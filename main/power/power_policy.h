/*
 * SPDX-FileCopyrightText: 2026 mmmtex
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：S31 运行时电源管理。有活动时锁最高主频，安静一段时间后降到空闲主频；
 * 面板扫描与推屏由显示出口自己加推屏锁，保证供数任务仍跑在最高主频。
 * 只调主频，不改电源轨；不启用 IDF 自动浅睡，浅睡仍由 main/power/sleep.c 的显式事务负责。
 *
 * English: S31 runtime power management. Hold the max CPU frequency while the UI is active
 * and drop to the idle frequency after a quiet period; every panel output takes its own
 * render lock through the display entry points so the line feeder still runs at max speed.
 * Frequency only, never the rails; IDF automatic light sleep stays off and the explicit
 * lock-screen transaction in main/power/sleep.c keeps owning light sleep.
 *
 * 本仓库自研：按 mogo S31 板级与上游 sleep.c 的显式事务实现，不含第三方代码。
 * Written in this repository for the mogo S31 board; contains no third-party code.
 *
 * 冻结：不在这里改电源轨、VCOM、波形或睡眠策略。
 * Frozen: no rail, VCOM, waveform or sleep-policy changes belong here.
 */

#pragma once

#include <stdbool.h>

/// 初始化运行时电源管理；必须在一帧显示输出之前调用。
/// Initialise runtime power management; must run before the first panel output.
void app_power_policy_init(void);

/// 有输入或待处理动作时调用：锁回最高主频，直到下一次空闲释放。
/// Call on input or pending work: regain the max frequency until the next idle release.
void app_power_policy_active(void);

/// 页面静止且静默够久时调用：允许降到空闲主频。
/// Call once the page is static and quiet long enough: allow the idle frequency.
void app_power_policy_idle(void);

/// 显示出口在真正扫描面板前加推屏锁；可嵌套，最外层负责升频。
/// Display entry points take the render lock before a real scan; nesting is counted and
/// only the outermost acquisition raises the frequency.
void app_power_policy_render_begin(void);

/// 与 `app_power_policy_render_begin()` 成对调用。
/// Paired with `app_power_policy_render_begin()`.
void app_power_policy_render_end(void);

/// 运行时电源管理是否真的生效（`CONFIG_PM_ENABLE` 且配置成功）。
/// Whether runtime power management is really active (`CONFIG_PM_ENABLE` configured successfully).
bool app_power_policy_ready(void);

/// USB 读卡期间持最高主频：USB PHY 的 48 MHz 时钟来自 PLL，降到 80 MHz 空闲档会掉钟，
/// 电脑端再也枚举不到设备。可重入，最外层负责升频。
/// Hold the max CPU frequency while the card is exposed over USB: the USB PHY's 48 MHz clock
/// comes from the PLL, and the 80 MHz idle step can drop it so the host never enumerates.
/// Nesting is counted; only the outermost acquisition raises the frequency.
void app_power_policy_usb_begin(void);
void app_power_policy_usb_end(void);
