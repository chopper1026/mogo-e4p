/* SPDX-License-Identifier: Apache-2.0
 * 中文：显示宿主测试用的 CACHE_L1 唤醒恢复桩接口。
 * English: CACHE_L1 wake-restore stub interface for display host regressions.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

bool cache_wake_restore_diag(uint32_t *icache_now, uint32_t *dcache_now,
                             uint32_t *icache_snap, uint32_t *dcache_snap);
void cache_wake_restore_apply(void);
