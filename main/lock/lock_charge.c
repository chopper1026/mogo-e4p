// 仅在锁屏主线程上临时合成，前缓冲始终交还干净底图，后缓冲保留真实推屏结果。
// Compose only on the lock thread. Return clean front pixels and keep the real panel history in back.
#include "lock_charge.h"
#include "ui_lock_charge.h"
#include "ui_kit.h"
#include "board_hardware.h"
#include "display.h"
#include "display_refresh.h"
#include "settings.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include <stdlib.h>

static ui_lock_charge_t s_drawn, s_painted;
static int64_t s_retry_us, s_last_paint_us;
static uint8_t *s_underlay;

static EpdRect charge_area(void) {
    // 日历顶栏居中留白，避开左右标题及下方边框。/ Use the gap between calendar headings above the border.
    if (app_settings_lock_style() == 4)
        return (EpdRect){(epd_rotated_display_width() - UI_LOCK_CHARGE_WIDTH) / 2,
                         38 - UI_LOCK_CHARGE_HEIGHT / 2, UI_LOCK_CHARGE_WIDTH, UI_LOCK_CHARGE_HEIGHT};
    return (EpdRect){epd_rotated_display_width() - UI_LOCK_CHARGE_WIDTH - 32, 32,
                     UI_LOCK_CHARGE_WIDTH, UI_LOCK_CHARGE_HEIGHT};
}

void lock_charge_begin(uint8_t *fb) {
    if (app_settings_lock_style() == APP_LOCK_STYLE_CLOCK) return;
    s_drawn = ui_lock_charge_current();
    if (!s_drawn.charging && !s_drawn.full) return;
    const EpdRect a = charge_area();
    s_underlay = heap_caps_malloc(a.width * a.height / 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_underlay) return;
    uint8_t *dst = s_underlay;
    for (int y = a.y; y < a.y + a.height; ++y)
        for (int x = a.x; x < a.x + a.width; x += 2)
            *dst++ = ui_read_pixel(fb, x, y) | (ui_read_pixel(fb, x+1, y) << 4);
    ui_lock_charge_draw(fb, a.x, a.y, s_drawn);
}

void lock_charge_end(uint8_t *fb, bool painted) {
    if (app_settings_lock_style() == APP_LOCK_STYLE_CLOCK) return;
    const bool missing = !s_underlay && (s_drawn.charging || s_drawn.full);
    if (s_underlay) {
        const EpdRect a = charge_area();
        const uint8_t *src = s_underlay;
        for (int y = a.y; y < a.y + a.height; ++y) {
            for (int x = a.x; x < a.x + a.width; x += 2) {
                uint8_t pair = *src++;
                epd_draw_pixel(x, y, pair << 4, fb);
                epd_draw_pixel(x+1, y, pair & 0xf0, fb);
            }
        }
        free(s_underlay);
        s_underlay = NULL;
    }
    if (painted) {
        s_painted = missing ? (ui_lock_charge_t){0} : s_drawn;
        s_last_paint_us = esp_timer_get_time();
    }
    s_retry_us = missing ? esp_timer_get_time() + INT64_C(30000000) :
                 painted ? 0 : esp_timer_get_time() + INT64_C(2000000);
}

bool lock_charge_due(void) {
    int64_t now = esp_timer_get_time();
    if (now < s_retry_us) return false;
    ui_lock_charge_t next = ui_lock_charge_current();
    if (next.full != s_painted.full || next.charging != s_painted.charging) return true;
    return next.percent != s_painted.percent && now - s_last_paint_us >= INT64_C(60000000);
}

bool lock_charge_tick(EpdiyHighlevelState *hl) {
    uint8_t *fb = epd_hl_get_framebuffer(hl);
    lock_charge_begin(fb);
    bool painted = false;
    if (!s_underlay && (s_drawn.full || s_drawn.charging)) {
        // 内存不足时保留原图，等正常轮询再试。/ Keep the original on allocation failure and retry on a later poll.
        lock_charge_end(fb, false);
        return false;
    }
    if (board_ioe_wake() == ESP_OK) {
        epd_poweron();
        enum EpdDrawError result = display_refresh_area(hl, DISPLAY_REFRESH_DETAIL, charge_area(), DISPLAY_REFRESH_DEFAULT);
        guard_draw_result(hl, result);
        epd_poweroff();
        painted = result == EPD_DRAW_SUCCESS;
    }
    (void)board_ioe_sleep(false);
    lock_charge_end(fb, painted);
    return true;
}
