/* SPDX-FileCopyrightText: 2026 mmmtex
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：宿主测试的运行时电源管理桩：只提供空实现，不参与频率控制。
 * English: Host-test stub for runtime power management: no-ops, no frequency control.
 *
 * 该文件只服务宿主回归，不参与固件构建；固件用 main/power/power_policy.c。
 * This stub exists for host regression only; firmware builds use main/power/power_policy.c.
 *
 * 冻结：不在此实现任何真实电源行为。
 * Frozen: never implement real power behaviour here.
 */

#pragma once

#include <stdbool.h>

static inline void app_power_policy_init(void) { }
static inline void app_power_policy_active(void) { }
static inline void app_power_policy_idle(void) { }
static inline void app_power_policy_render_begin(void) { }
static inline void app_power_policy_render_end(void) { }
static inline bool app_power_policy_ready(void) { return false; }
