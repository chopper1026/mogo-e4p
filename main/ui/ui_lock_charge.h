// 待机充电标记，无采样和推屏。/ Standby charge badge, without sampling or presentation.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define UI_LOCK_CHARGE_WIDTH 128
#define UI_LOCK_CHARGE_HEIGHT 52

typedef struct {
    bool charging; ///< 充电进行中 / Charging active
    bool full;     ///< 本轮已确认满电 / Confirmed full in this cycle
    int percent;   ///< 充电进度，仅普通充电使用 / Progress during normal charging only
} ui_lock_charge_t;

/// 只读电源快照，空闲或未知时返回全零。/ Read the snapshot, returning zero for idle or unknown.
ui_lock_charge_t ui_lock_charge_current(void);
/// 以左上角为锚点叠加提示，普通待机不改动底图。/ Paint from the top left, preserving idle artwork.
void ui_lock_charge_draw(uint8_t *fb, int x, int y, ui_lock_charge_t charge);
