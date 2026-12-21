/*
 * SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * 中文：首页 Bento 卡片统一边框样式渲染原语（支持默认「细灰圆角」、「纸雕浮影」与「无边框」三种可选样式，像素中心圆方程无缝对齐）。
 * English: Unified Home Bento card chrome supporting selectable Soft Border (default), Paper Lift and Borderless styles with pixel-center circle math.
 */
#pragma once
#include "ui_home_grid.h"
#include <stdint.h>

uint8_t app_home_card_style(void);

/// 返回当前生效卡片边框样式的圆角半径（细灰圆角与无边框 20 / 纸雕浮影 10）。
/// Return active card corner radius (20 for Soft Border / Borderless, 10 for Paper Lift).
static inline int ui_home_card_radius(void) {
    return ui_home_card_radius_for(app_home_card_style());
}

/// 返回当前生效卡片边框样式对应的卡面矩形（严格位于网格槽内）。
/// Return active card face rectangle inside a grid slot.
static inline EpdRect ui_home_card_face_rect(EpdRect r) {
    return ui_home_card_face_rect_for(r, app_home_card_style());
}

/// 按与纸影/边框完全一致的圆角像素掩码填充卡面区域，绝不覆盖卡面外侧的纸影像素。
/// Fill the card face using the exact same corner pixel mask as shadow and border, never touching exterior shadow pixels.
static inline void ui_home_card_fill_face(uint8_t *fb, EpdRect face, uint8_t gray) {
    if (!fb || face.width <= 0 || face.height <= 0) return;
    int r = ui_home_card_radius();
    if (r * 2 > face.width) r = face.width / 2;
    if (r * 2 > face.height) r = face.height / 2;
    if (r <= 0) {
        ui_fill_round_rect_raw(fb, face, 0, gray);
        return;
    }
    if (face.width > r * 2) {
        ui_fill_round_rect_raw(fb, (EpdRect){face.x + r, face.y, face.width - r * 2, face.height}, 0, gray);
    }
    if (face.height > r * 2) {
        ui_fill_round_rect_raw(fb, (EpdRect){face.x, face.y + r, r, face.height - r * 2}, 0, gray);
        ui_fill_round_rect_raw(fb, (EpdRect){face.x + face.width - r, face.y + r, r, face.height - r * 2}, 0, gray);
    }
    const int outer2 = r * r + r;
    const int tl_x = face.x + r;
    const int tl_y = face.y + r;
    const int tr_x = face.x + face.width - 1 - r;
    const int tr_y = face.y + r;
    const int bl_x = face.x + r;
    const int bl_y = face.y + face.height - 1 - r;
    const int br_x = face.x + face.width - 1 - r;
    const int br_y = face.y + face.height - 1 - r;
    for (int dy = 0; dy <= r; ++dy) {
        for (int dx = 0; dx <= r; ++dx) {
            if (dx * dx + dy * dy > outer2) continue;
            epd_draw_pixel(tl_x - dx, tl_y - dy, gray, fb);
            epd_draw_pixel(tr_x + dx, tr_y - dy, gray, fb);
            epd_draw_pixel(bl_x - dx, bl_y + dy, gray, fb);
            epd_draw_pixel(br_x + dx, br_y + dy, gray, fb);
        }
    }
}

/// 绘制卡片底托：清空网格槽区；纸雕浮影样式在卡面外侧铺设 6px 4bpp 渐淡纸影，细灰圆角与无边框保持纯白无阴影。
/// Paint card base: clear slot; Paper Lift adds a 6px 4bpp feathered exterior shadow while Soft Border and Borderless stay flat white.
static inline EpdRect ui_home_card_begin(uint8_t *fb, EpdRect region) {
    const uint8_t style = app_home_card_style();
    const EpdRect face = ui_home_card_face_rect_for(region, style);
    if (!fb || face.width <= 0 || face.height <= 0) return face;
    ui_fill_round_rect_raw(fb, region, 0, 255);
    const int sh = ui_home_card_shadow_for(style);
    const int r = ui_home_card_radius_for(style);
    if (sh > 0 && region.width > sh && region.height > sh) {
        // 6 级 4bpp 自然纸影由近及远渐淡入白纸（0x60 -> 0xE0），严格跳过卡面内部。
        // 6-step native 4bpp feathered paper shadow fading into white (0x60 -> 0xE0), strictly outside face.
        static const uint8_t k_shadow_gray[6] = {0x60u, 0x70u, 0x90u, 0xB0u, 0xC0u, 0xE0u};
        const int max_d = sh <= 6 ? sh : 6;
        for (int py = region.y; py < region.y + region.height; ++py) {
            int ry = py - face.y;
            int start_px = (ry >= face.height - r) ? region.x : (face.x + face.width - r);
            if (start_px < region.x) start_px = region.x;
            for (int px = start_px; px < region.x + region.width; ++px) {
                int rx = px - face.x;
                if (ui_home_card_in_round_rect(rx, ry, face.width, face.height, r)) continue;
                for (int d = 1; d <= max_d; ++d) {
                    if (ui_home_card_in_round_rect(rx - d, ry - d, face.width, face.height, r)) {
                        epd_draw_pixel(px, py, k_shadow_gray[d - 1], fb);
                        break;
                    }
                }
            }
        }
    }
    return face;
}

/// 绘制卡片外框：按像素中心圆方程绘制无缝圆角边框（细灰圆角 1px 0x90 / 纸雕浮影 2px 0x20 / 无边框不绘制）。
/// Paint card border using the exact pixel-center circle equation (Soft: 1px 0x90, Paper Lift: 2px 0x20, Borderless: none).
static inline void ui_home_card_end(uint8_t *fb, EpdRect region) {
    const uint8_t style = app_home_card_style();
    if (style == UI_HOME_CARD_STYLE_NONE) return;
    const EpdRect face = ui_home_card_face_rect_for(region, style);
    if (!fb || face.width <= 4 || face.height <= 4) return;
    int r = ui_home_card_radius_for(style);
    if (r * 2 > face.width) r = face.width / 2;
    if (r * 2 > face.height) r = face.height / 2;
    const bool paper = style == UI_HOME_CARD_STYLE_PAPER;
    const uint8_t ink = paper ? UI_HOME_CARD_BORDER_PAPER : UI_HOME_CARD_BORDER_SOFT;
    const int t = paper ? 2 : 1;

    if (face.width > r * 2) {
        ui_fill_round_rect_raw(fb, (EpdRect){face.x + r, face.y, face.width - r * 2, t}, 0, ink);
        ui_fill_round_rect_raw(fb, (EpdRect){face.x + r, face.y + face.height - t, face.width - r * 2, t}, 0, ink);
    }
    if (face.height > r * 2) {
        ui_fill_round_rect_raw(fb, (EpdRect){face.x, face.y + r, t, face.height - r * 2}, 0, ink);
        ui_fill_round_rect_raw(fb, (EpdRect){face.x + face.width - t, face.y + r, t, face.height - r * 2}, 0, ink);
    }
    if (r <= 0) return;

    const int outer2 = r * r + r;
    const int inner_r = r > t ? r - t : 0;
    const int inner2 = inner_r * inner_r + inner_r;
    const int tl_x = face.x + r;
    const int tl_y = face.y + r;
    const int tr_x = face.x + face.width - 1 - r;
    const int tr_y = face.y + r;
    const int bl_x = face.x + r;
    const int bl_y = face.y + face.height - 1 - r;
    const int br_x = face.x + face.width - 1 - r;
    const int br_y = face.y + face.height - 1 - r;

    for (int dy = 0; dy <= r; ++dy) {
        for (int dx = 0; dx <= r; ++dx) {
            int d2 = dx * dx + dy * dy;
            if (d2 > outer2 || d2 <= inner2) continue;
            epd_draw_pixel(tl_x - dx, tl_y - dy, ink, fb);
            epd_draw_pixel(tr_x + dx, tr_y - dy, ink, fb);
            epd_draw_pixel(bl_x - dx, bl_y + dy, ink, fb);
            epd_draw_pixel(br_x + dx, br_y + dy, ink, fb);
        }
    }
}
