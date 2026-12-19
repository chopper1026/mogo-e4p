// 静态锁屏的临时充电提示。/ Transient charge overlay for static lock art.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "epd_highlevel.h"

/// 在锁屏整帧推送前暂存提示区并合成，时钟自行排版。/ Composite before a lock scan. Clocks own their layout.
void lock_charge_begin(uint8_t *fb);
/// 每次 begin 后配对调用，写缓存前恢复底图。/ Pair with every begin to restore clean art before caching.
void lock_charge_end(uint8_t *fb, bool painted);
/// 仅在状态变化且到达刷新时机时请求推屏。/ Request a scan only when a visible change is due.
bool lock_charge_due(void);
/// 已暂停外设的锁屏内更新，返回是否尝试刷新。/ Attempt an update with peripherals parked.
bool lock_charge_tick(EpdiyHighlevelState *hl);
