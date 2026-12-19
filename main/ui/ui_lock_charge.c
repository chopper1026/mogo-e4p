// 使用内置字形，浅睡更新不切换阅读字体或访问卡上字体。
// Use built-in glyphs so standby updates never switch reader fonts or access card fonts.
#include "ui_lock_charge.h"
#include "ui_kit.h"
#include "ui_font.h"
#include "ui_locale.h"
#include "device_power.h"
#include <stdio.h>

ui_lock_charge_t ui_lock_charge_current(void) {
    const pmu_snapshot_t *pmu = device_power_get();
    int percent = pmu_battery_percent(pmu);
    if (percent < 0) return (ui_lock_charge_t){0};
    switch (pmu->charge_indicator) {
        case PMU_INDICATOR_CHARGING: return (ui_lock_charge_t){.charging=true, .percent=percent};
        case PMU_INDICATOR_TAPER: return (ui_lock_charge_t){.charging=true, .full=true};
        case PMU_INDICATOR_FULL: return (ui_lock_charge_t){.full=true};
        default: return (ui_lock_charge_t){0};
    }
}

void ui_lock_charge_draw(uint8_t *fb, int x, int y, ui_lock_charge_t charge) {
    if (!fb || (!charge.charging && !charge.full)) return;
    char number[8];
    const char *text;
    int px = 30;
    if (charge.full) text = ui_tr("已满");
    else if (charge.percent >= 100) text = ui_tr("充电中");
    else {
        snprintf(number, sizeof(number), "%u%%", (unsigned)(uint8_t)charge.percent);
        text = number;
        px = 38;
    }
    const EpdRect outer = {x, y, UI_LOCK_CHARGE_WIDTH, UI_LOCK_CHARGE_HEIGHT};
    const int cy = y + outer.height / 2;
    const int radius = outer.height / 2 - 1;
    ui_fill_round_rect_raw(fb, outer, radius, UI_GRAY_WHITE);
    ui_fill_round_rect_raw(fb, ui_inset_rect(outer, 2), radius - 2, UI_GRAY_BLACK);
    if (!charge.full) ui_fill_round_rect_raw(fb, ui_inset_rect(outer, 4), radius - 4, UI_GRAY_WHITE);
    ui_draw_icon(fb, x+28, cy, 32, charge.charging ? UI_ICON_ZAP : UI_ICON_CHECK,
                 charge.full ? UI_GRAY_WHITE : UI_GRAY_BLACK);
    int above, below;
    while (px > 12 && ui_font_text_width_px(px, text) > 72) --px;
    ui_font_measure_line_px(px, text, &above, &below);
    ui_font_draw_text_px(fb, x+79, cy+(above-below)/2, px, text, EPD_DRAW_ALIGN_CENTER,
                         charge.full ? 15 : 0, charge.full ? 0 : 15, false);
}
