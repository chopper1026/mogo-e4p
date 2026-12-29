/*
 * SPDX-FileCopyrightText: 2026 mogo
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * 中文：系统升级页纯绘制与命中实现，复用 64× 超采样 SDF 灰阶图标与 4×4 亚像素抗锯齿圆盘。
 * English: Paint-only and hit-test implementation for System Upgrade using 64x SDF gray4 icons
 * and 4x4 subpixel anti-aliased discs.
 */
#include "ui_upgrade_view.h"

#include <stdio.h>
#include <string.h>

#include "../assets/upgrade_icons.inc"
#include "ui_kit.h"
#include "ui_locale.h"

/* ---- 布局常量（绘制与命中共用）/ Shared layout geometry ---- */

enum {
    CARD_X = 36,
    CARD_W = 612,
    CARD_RADIUS = 26,

    HERO_CX = 342,
    HERO_MAIN_CY = 248,
    HERO_CONFIRM_CY = 242,

    CTA_X = 162,
    CTA_Y = 424,
    CTA_W = 360,
    CTA_H = 66,

    DL_CARD_Y = 422,
    DL_CARD_H = 196,
    DL_TRACK_X = 68,
    DL_TRACK_Y = 506,
    DL_TRACK_W = 548,
    DL_TRACK_H = 12,
    DL_TRACK_R = 6,
    DL_CANCEL_X = 452,
    DL_CANCEL_Y = 538,
    DL_CANCEL_W = 164,
    DL_CANCEL_H = 52,

    HIST_SEC_Y = 532,
    HIST_CARD_Y = 558,
    HIST_CARD_H = 296,
    HIST_COMPACT_SEC_Y = 656,
    HIST_COMPACT_CARD_Y = 682,
    HIST_COMPACT_CARD_H = 220,

    AUTO_CARD_Y = 894,
    AUTO_DL_CARD_Y = 932,
    AUTO_CARD_H = 118,

    HIST_BACK_X = 192,
    HIST_BACK_Y = 916,
    HIST_BACK_W = 300,
    HIST_BACK_H = 68,
};

/* ---- 4-bit GRAY4 抗锯齿原语 / Anti-aliased GRAY4 primitives (0=black..15=white) ---- */

static inline uint8_t gray4_to_8(uint8_t g4) {
    return (uint8_t)(g4 * 17u);
}

static void put_gray4(uint8_t *fb, int x, int y, uint8_t g4) {
    if (!fb || x < 0 || y < 0 || x >= UI_LOCK_WIDTH || y >= UI_LOCK_HEIGHT) return;
    epd_draw_pixel(x, y, gray4_to_8(g4), fb);
}

static void draw_disc(uint8_t *fb, int cx, int cy, int r, uint8_t fg4) {
    if (!fb || r <= 0) return;
    const int inner = r > 2 ? r - 2 : 0;
    const int inner2 = inner * inner;
    const int lim = 8 * r;
    const int lim2 = lim * lim;
    for (int dy = -r - 1; dy <= r + 1; ++dy) {
        const int py = cy + dy;
        if (py < 0 || py >= UI_LOCK_HEIGHT) continue;
        const int dy2 = dy * dy;
        int span = 0;
        if (inner > 0 && dy2 <= inner2) {
            while ((span + 1) * (span + 1) + dy2 <= inner2) ++span;
            int lx = cx - span;
            int rx = cx + span;
            if (lx < 0) lx = 0;
            if (rx >= UI_LOCK_WIDTH) rx = UI_LOCK_WIDTH - 1;
            if (lx <= rx) ui_fill_rect_fast((EpdRect){lx, py, rx - lx + 1, 1}, gray4_to_8(fg4), fb);
        }
        for (int side = 0; side < 2; ++side) {
            int start = (inner > 0 && dy2 <= inner2) ? span + 1 : (side ? 1 : 0);
            for (int ax = start; ax <= r + 1; ++ax) {
                int dx = side ? -ax : ax;
                if (side && ax == 0) continue;
                int px = cx + dx;
                if (px < 0 || px >= UI_LOCK_WIDTH) continue;
                int hits = 0;
                for (int sy = -3; sy <= 3; sy += 2) {
                    int qy = 8 * dy + sy;
                    int qy2 = qy * qy;
                    for (int sx = -3; sx <= 3; sx += 2) {
                        int qx = 8 * dx + sx;
                        if (qx * qx + qy2 <= lim2) ++hits;
                    }
                }
                if (!hits) continue;
                if (hits == 16) {
                    put_gray4(fb, px, py, fg4);
                } else {
                    unsigned bg = ui_read_pixel(fb, px, py);
                    uint8_t blended = (uint8_t)((bg * (unsigned)(16 - hits) + (unsigned)fg4 * (unsigned)hits + 8u) / 16u);
                    put_gray4(fb, px, py, blended);
                }
            }
        }
    }
}

static void blit_sdf_icon(uint8_t *fb, int cx, int cy, const unsigned char *mask, int size, uint8_t fg4) {
    if (!fb || !mask || size <= 0) return;
    const int ox = cx - size / 2;
    const int oy = cy - size / 2;
    for (int y = 0; y < size; ++y) {
        const int py = oy + y;
        if (py < 0 || py >= UI_LOCK_HEIGHT) continue;
        for (int x = 0; x < size; ++x) {
            const int px = ox + x;
            if (px < 0 || px >= UI_LOCK_WIDTH) continue;
            const int idx = y * size + x;
            const unsigned a = (mask[idx / 2] >> ((idx & 1) ? 0 : 4)) & 15u;
            if (a == 15u) continue;
            if (a == 0u) {
                put_gray4(fb, px, py, fg4);
            } else {
                const unsigned bg = ui_read_pixel(fb, px, py);
                const uint8_t blended = (uint8_t)((bg * a + (unsigned)fg4 * (15u - a) + 7u) / 15u);
                put_gray4(fb, px, py, blended);
            }
        }
    }
}

static void draw_soft_card(uint8_t *fb, EpdRect r, int radius, uint8_t fill4, uint8_t border4) {
    const uint8_t mid4 = (uint8_t)((border4 + fill4 + 1u) / 2u);
    ui_fill_round_rect_raw(fb, r, radius, gray4_to_8(fill4));
    ui_draw_round_rect_raw(fb, r, radius, gray4_to_8(border4));
    if (r.width > 2 && r.height > 2) {
        ui_draw_round_rect_raw(fb, ui_inset_rect(r, 1), radius > 0 ? radius - 1 : 0, gray4_to_8(mid4));
    }
}

static void draw_text_line(uint8_t *fb, int x, int cy, int max_w, int max_h, int base_px,
                           const char *text, enum EpdFontFlags align, uint8_t ink4, uint8_t paper4, bool bold) {
    if (!fb || !text || !text[0]) return;
    const char *shown = ui_tr(text);
    int px = ui_text_fit_px(ui_text_effective_px(base_px), max_w, max_h, shown);
    if (px <= 0) px = 14;
    if (bold && ink4 == 0 && paper4 == 15) {
        ui_text_title_bold_vc(fb, x, cy, px, shown, NULL, align);
    } else {
        ui_text_title_ink_vc(fb, x, cy, px, shown, NULL, align, ink4, paper4);
    }
}

static void draw_pill_btn(uint8_t *fb, EpdRect r, int base_px, const char *label, bool strong, bool disabled) {
    const int rad = r.height / 2;
    if (strong) {
        ui_fill_round_rect_raw(fb, r, rad, UI_GRAY_BLACK);
        draw_text_line(fb, r.x + r.width / 2, r.y + r.height / 2, r.width - 32, r.height - 14,
                       base_px, label, EPD_DRAW_ALIGN_CENTER, 15, 0, false);
    } else {
        draw_soft_card(fb, r, rad, 15, disabled ? 9 : 3);
        draw_text_line(fb, r.x + r.width / 2, r.y + r.height / 2, r.width - 32, r.height - 14,
                       base_px, label, EPD_DRAW_ALIGN_CENTER, disabled ? 6 : 0, 15, false);
    }
}

static void draw_hero_emblem(uint8_t *fb, int cx, int cy, int outer_r, int inner_r,
                             const unsigned char *icon48, bool dot_badge) {
    draw_disc(fb, cx, cy, outer_r, 3);
    draw_disc(fb, cx, cy, outer_r - 2, 15);
    draw_disc(fb, cx, cy, inner_r, 14);
    blit_sdf_icon(fb, cx, cy, icon48, 48, 0);
    if (dot_badge) {
        const int bx = cx + outer_r - 13;
        const int by = cy - outer_r + 13;
        draw_disc(fb, bx, by, 13, 15);
        draw_disc(fb, bx, by, 9, 0);
    }
}

/* ---- 文本与格式化工具 / Text and formatting helpers ---- */

static void format_version_tag(char *out, size_t cap, const char *version) {
    if (!out || !cap) return;
    if (!version || !version[0]) {
        out[0] = 0;
        return;
    }
    if (version[0] == 'v' || version[0] == 'V') snprintf(out, cap, "%s", version);
    else snprintf(out, cap, "v%s", version);
}

static void format_mb(char *out, size_t cap, uint64_t bytes) {
    unsigned long mb100 = (unsigned long)((bytes * 100u + 524288u) / 1048576u);
    snprintf(out, cap, "%lu.%02lu MB", mb100 / 100u, mb100 % 100u);
}

uint32_t ui_upgrade_percent(const pico_update_status_t *status) {
    if (!status || !status->release.size) return 0;
    uint32_t pct = (uint32_t)((uint64_t)status->received * 100u / status->release.size);
    return pct > 100u ? 100u : pct;
}

EpdRect ui_upgrade_progress_area(void) {
    return (EpdRect){64, 438, 556, 152};
}

EpdRect ui_upgrade_confirm_button_rect(bool online, bool accept) {
    return (EpdRect){accept ? 354 : 36, online ? 898 : 680, 294, 74};
}

bool ui_upgrade_next_note_line(const char **cursor, char *line, size_t cap, int px, int max_width) {
    if (!cursor || !*cursor || !line || cap < 5 || px <= 0 || max_width <= 0) return false;
    const char *p = *cursor;
    while (*p && (strchr("\r\n\t ;", *p) || !strncmp(p, "；", 3))) {
        p += !strncmp(p, "；", 3) ? 3 : 1;
    }
    size_t used = 0;
    line[0] = 0;
    while (*p && !strchr("\r\n;", *p) && strncmp(p, "；", 3)) {
        unsigned char lead = (unsigned char)*p;
        size_t bytes = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
        if (bytes > strlen(p) || used + bytes >= cap) break;
        memcpy(line + used, p, bytes);
        line[used + bytes] = 0;
        if (used && ui_text_fixed_width_px(px, line) > max_width) {
            line[used] = 0;
            break;
        }
        used += bytes;
        p += bytes;
    }
    *cursor = p;
    return used != 0;
}

static void draw_wrapped_notes(uint8_t *fb, int x, int top_y, int max_w, int max_lines,
                               int base_px, int line_step, const char *raw_notes, uint8_t ink4) {
    const char *cursor = (raw_notes && raw_notes[0]) ? raw_notes : ui_tr("本次更新暂无说明");
    int px = ui_text_effective_px(base_px);
    if (px > line_step - 6) px = line_step - 6;
    if (px < 16) px = 16;

    char line[384];
    for (int row = 0; row < max_lines && ui_upgrade_next_note_line(&cursor, line, sizeof(line), px, max_w); ++row) {
        const char *peek = cursor;
        while (*peek && (strchr("\r\n\t ;", *peek) || !strncmp(peek, "；", 3))) {
            peek += !strncmp(peek, "；", 3) ? 3 : 1;
        }
        if (row == max_lines - 1 && *peek) {
            size_t used = strlen(line);
            while (used && (used + 4 > sizeof(line) || ui_text_fixed_width_px(px, line) > max_w - px)) {
                do { --used; } while (used && ((unsigned char)line[used] & 0xC0) == 0x80);
                line[used] = 0;
            }
            memcpy(line + used, "…", 4);
        }
        ui_text_title_ink_vc(fb, x, top_y + row * line_step + px / 2, px, line, NULL,
                             EPD_DRAW_ALIGN_LEFT, ink4, 15);
    }
}

/* ---- 进度条与增量更新 / Progress bar and additive delta refresh ---- */

static void draw_progress_percent(uint8_t *fb, uint32_t pct) {
    ui_fill_rect_fast((EpdRect){440, 440, 180, 46}, UI_GRAY_WHITE, fb);
    char label[12];
    snprintf(label, sizeof(label), "%lu%%", (unsigned long)pct);
    draw_text_line(fb, 616, 463, 174, 44, 32, label, EPD_DRAW_ALIGN_RIGHT, 0, 15, true);
}

static void draw_progress_bytes(uint8_t *fb, uint64_t received, uint64_t total) {
    ui_fill_rect_fast((EpdRect){66, 544, 376, 40}, UI_GRAY_WHITE, fb);
    if (!total) return;
    char dl[24], tot[24], span[64];
    format_mb(dl, sizeof(dl), received);
    format_mb(tot, sizeof(tot), total);
    snprintf(span, sizeof(span), "%s / %s", dl, tot);
    draw_text_line(fb, 68, 564, 370, 36, 19, span, EPD_DRAW_ALIGN_LEFT, 5, 15, false);
}

static void draw_progress_fill_additive(uint8_t *fb, int target_w, int prev_w) {
    if (target_w <= 0) return;
    if (target_w > DL_TRACK_W) target_w = DL_TRACK_W;
    if (target_w < DL_TRACK_H) target_w = DL_TRACK_H;
    if (prev_w <= 0) {
        ui_fill_round_rect_raw(fb, (EpdRect){DL_TRACK_X, DL_TRACK_Y, target_w, DL_TRACK_H},
                               DL_TRACK_R, UI_GRAY_BLACK);
        return;
    }
    if (target_w <= prev_w) return;
    // 只追加右侧新增黑色像素，不擦除已完成的黑色段。
    // Append only newly reached black pixels on the right; never erase completed black ink.
    int start_x = DL_TRACK_X + prev_w - DL_TRACK_R;
    if (start_x < DL_TRACK_X) start_x = DL_TRACK_X;
    int seg_w = (DL_TRACK_X + target_w) - start_x;
    if (seg_w < DL_TRACK_H) {
        start_x = DL_TRACK_X + target_w - DL_TRACK_H;
        if (start_x < DL_TRACK_X) start_x = DL_TRACK_X;
        seg_w = (DL_TRACK_X + target_w) - start_x;
    }
    ui_fill_round_rect_raw(fb, (EpdRect){start_x, DL_TRACK_Y, seg_w, DL_TRACK_H},
                           DL_TRACK_R, UI_GRAY_BLACK);
}

static void draw_download_card(uint8_t *fb, const pico_update_status_t *status,
                               ui_upgrade_progress_state_t *progress) {
    draw_soft_card(fb, (EpdRect){CARD_X, DL_CARD_Y, CARD_W, DL_CARD_H}, CARD_RADIUS, 15, 7);
    draw_text_line(fb, 68, 463, 366, 38, 23, "下载并写入空闲分区", EPD_DRAW_ALIGN_LEFT, 0, 15, true);

    const uint32_t pct = ui_upgrade_percent(status);
    draw_progress_percent(fb, pct);

    ui_fill_round_rect_raw(fb, (EpdRect){DL_TRACK_X, DL_TRACK_Y, DL_TRACK_W, DL_TRACK_H},
                           DL_TRACK_R, gray4_to_8(13));
    int width = (int)((uint64_t)DL_TRACK_W * pct / 100u);
    if (width > 0) draw_progress_fill_additive(fb, width, 0);
    if (progress) {
        progress->bar_width = width;
        progress->percent = pct;
    }

    draw_progress_bytes(fb, status ? status->received : 0, status ? status->release.size : 0);
    draw_pill_btn(fb, (EpdRect){DL_CANCEL_X, DL_CANCEL_Y, DL_CANCEL_W, DL_CANCEL_H},
                  20, "取消下载", false, false);
}

void ui_upgrade_view_draw_progress_delta(uint8_t *fb, const pico_update_status_t *status,
                                         ui_upgrade_progress_state_t *progress) {
    if (!fb || !status) return;
    const uint32_t pct = ui_upgrade_percent(status);
    const int target_w = (int)((uint64_t)DL_TRACK_W * pct / 100u);
    const int prev_w = progress ? progress->bar_width : 0;
    if (progress && target_w <= prev_w && pct <= progress->percent) return;
    draw_progress_percent(fb, pct);
    if (target_w > prev_w) draw_progress_fill_additive(fb, target_w, prev_w);
    draw_progress_bytes(fb, status->received, status->release.size);
    if (progress) {
        if (target_w > progress->bar_width) progress->bar_width = target_w;
        if (pct > progress->percent) progress->percent = pct;
    }
}

/* ---- 最近一次升级记录预览卡 / Latest upgrade summary card ---- */

static void draw_history_card(uint8_t *fb, const ota_history_t *history, bool compact) {
    const int sec_y = compact ? HIST_COMPACT_SEC_Y : HIST_SEC_Y;
    const int top = compact ? HIST_COMPACT_CARD_Y : HIST_CARD_Y;
    const int height = compact ? HIST_COMPACT_CARD_H : HIST_CARD_H;

    draw_text_line(fb, 50, sec_y, 580, 32, 20, "最近一次升级记录", EPD_DRAW_ALIGN_LEFT, 5, 15, false);
    draw_soft_card(fb, (EpdRect){CARD_X, top, CARD_W, height}, CARD_RADIUS, 15, 7);

    if (!history || !history->valid) {
        const int mid = top + height / 2;
        draw_text_line(fb, HERO_CX, mid - 18, 540, 38, 24, "暂无 OTA 升级记录",
                       EPD_DRAW_ALIGN_CENTER, 3, 15, true);
        draw_text_line(fb, HERO_CX, mid + 24, 540, 34, 18, "通过联网升级后，将自动保存最近一次更新日志",
                       EPD_DRAW_ALIGN_CENTER, 6, 15, false);
        return;
    }

    const int head_y = top + 44;
    draw_text_line(fb, 66, head_y, 240, 36, 25, history->version, EPD_DRAW_ALIGN_LEFT, 0, 15, true);
    if (history->date[0]) {
        int vpx = ui_text_fit_px(ui_text_effective_px(25), 240, 36, history->version);
        int vw = ui_text_fixed_width_px(vpx > 0 ? vpx : 25, history->version);
        if (vw > 230) vw = 230;
        const int pill_x = 66 + vw + 14;
        if (pill_x + 122 < 474) {
            ui_fill_round_rect_raw(fb, (EpdRect){pill_x, head_y - 15, 122, 30}, 15, gray4_to_8(14));
            draw_text_line(fb, pill_x + 61, head_y, 110, 26, 15, history->date,
                           EPD_DRAW_ALIGN_CENTER, 3, 14, false);
        }
    }
    draw_text_line(fb, 618, head_y, 146, 32, 19, "完整日志 ›", EPD_DRAW_ALIGN_RIGHT, 4, 15, false);
    ui_fill_rect_fast((EpdRect){66, top + 74, 552, 2}, gray4_to_8(13), fb);

    draw_wrapped_notes(fb, 66, top + 90, 552, compact ? 3 : 4, 21, 33, history->notes, 2);
    if (!compact) {
        draw_text_line(fb, 66, top + height - 28, 552, 30, 17, "点击卡片查看完整更新日志",
                       EPD_DRAW_ALIGN_LEFT, 6, 15, false);
    }
}

/* ---- 自动检查 OTA 卡片 / Auto-check OTA setting card ---- */

static void draw_auto_card(uint8_t *fb, int top, bool enabled) {
    draw_soft_card(fb, (EpdRect){CARD_X, top, CARD_W, AUTO_CARD_H}, CARD_RADIUS, 15, 7);
    ui_fill_round_rect_raw(fb, (EpdRect){64, top + 32, 54, 54}, 14, gray4_to_8(13));
    blit_sdf_icon(fb, 91, top + 59, upgrade_icon_sync_28, 28, 1);

    draw_text_line(fb, 138, top + 44, 382, 36, 24, "自动检查 OTA 更新", EPD_DRAW_ALIGN_LEFT, 0, 15, true);
    draw_text_line(fb, 138, top + 82, 382, 32, 18, "每 12 小时静默检查", EPD_DRAW_ALIGN_LEFT, 6, 15, false);

    // 4×4 亚像素抗锯齿胶囊开关 / Anti-aliased pill toggle switch
    const EpdRect track = {536, top + 37, 80, 44};
    if (enabled) {
        ui_fill_round_rect_raw(fb, track, 22, UI_GRAY_BLACK);
        draw_disc(fb, track.x + track.width - 22, track.y + 22, 17, 15);
    } else {
        ui_fill_round_rect_raw(fb, track, 22, gray4_to_8(8));
        ui_fill_round_rect_raw(fb, ui_inset_rect(track, 1), 21, gray4_to_8(13));
        draw_disc(fb, track.x + 22, track.y + 22, 18, 5);
        draw_disc(fb, track.x + 22, track.y + 22, 17, 15);
    }
}

/* ---- 模式二：发现新版本确认页 / Mode 2: Confirmation screen ---- */

static void draw_confirm_view(uint8_t *fb, const ui_upgrade_view_t *view) {
    const pico_update_status_t *st = view->status;
    draw_hero_emblem(fb, HERO_CX, HERO_CONFIRM_CY, 54, 42, upgrade_icon_up_48, true);

    char heading[80];
    char sub[112];
    if (view->confirm_online && st) {
        snprintf(heading, sizeof(heading), ui_tr("发现新版本 %s"), st->release.version);
        if (st->release.size > 0) {
            char sz[24];
            format_mb(sz, sizeof(sz), st->release.size);
            snprintf(sub, sizeof(sub), ui_tr("当前版本 %s  ·  %s"),
                     view->running_version ? view->running_version : "", sz);
        } else {
            snprintf(sub, sizeof(sub), ui_tr("当前版本 %s"),
                     view->running_version ? view->running_version : "");
        }
    } else {
        snprintf(heading, sizeof(heading), "%s", ui_tr("确认 TF 卡升级"));
        snprintf(sub, sizeof(sub), ui_tr("目标版本 %s"),
                 (view->local_candidate && view->local_candidate[0]) ? view->local_candidate : "");
    }
    draw_text_line(fb, HERO_CX, 336, 612, 46, 33, heading, EPD_DRAW_ALIGN_CENTER, 0, 15, true);
    draw_text_line(fb, HERO_CX, 378, 612, 34, 20, sub, EPD_DRAW_ALIGN_CENTER, 5, 15, false);

    if (view->confirm_online && st) {
        draw_soft_card(fb, (EpdRect){CARD_X, 418, CARD_W, 444}, CARD_RADIUS, 15, 7);
        draw_text_line(fb, 66, 464, 410, 36, 24, "新版本更新内容", EPD_DRAW_ALIGN_LEFT, 0, 15, true);
        if (view->signed_build) {
            ui_fill_round_rect_raw(fb, (EpdRect){500, 446, 118, 34}, 17, gray4_to_8(14));
            draw_text_line(fb, 559, 463, 108, 28, 17, "官方签名", EPD_DRAW_ALIGN_CENTER, 2, 14, false);
        }
        ui_fill_rect_fast((EpdRect){66, 498, 552, 2}, gray4_to_8(13), fb);
        draw_wrapped_notes(fb, 66, 518, 552, 6, 22, 36, st->release.notes, 1);

        ui_fill_round_rect_raw(fb, (EpdRect){62, 772, 560, 64}, 16, gray4_to_8(14));
        draw_text_line(fb, HERO_CX, 804, 536, 36, 18, "升级期间请保持供电，完成后自动重启，数据保留",
                       EPD_DRAW_ALIGN_CENTER, 3, 14, false);
    } else {
        draw_soft_card(fb, (EpdRect){CARD_X, 418, CARD_W, 224}, CARD_RADIUS, 15, 7);
        draw_text_line(fb, HERO_CX, 486, 540, 38, 24, "将从 TF 卡写入空闲分区",
                       EPD_DRAW_ALIGN_CENTER, 0, 15, true);
        ui_fill_round_rect_raw(fb, (EpdRect){62, 542, 560, 64}, 16, gray4_to_8(14));
        draw_text_line(fb, HERO_CX, 574, 536, 36, 18, "升级期间请保持供电，完成后自动重启，数据保留",
                       EPD_DRAW_ALIGN_CENTER, 3, 14, false);
    }

    draw_pill_btn(fb, ui_upgrade_confirm_button_rect(view->confirm_online, false), 24,
                  view->confirm_online ? "稍后提醒" : "取消", false, false);
    draw_pill_btn(fb, ui_upgrade_confirm_button_rect(view->confirm_online, true), 24,
                  view->confirm_online ? "立即更新" : "确认升级", true, false);
}

/* ---- 模式三：完整更新日志页 / Mode 3: Full changelog screen ---- */

static void draw_history_view(uint8_t *fb, const ui_upgrade_view_t *view) {
    const ota_history_t *h = view->history;
    draw_soft_card(fb, (EpdRect){CARD_X, 196, CARD_W, 144}, CARD_RADIUS, 14, 10);
    draw_disc(fb, 108, 268, 36, 3);
    draw_disc(fb, 108, 268, 34, 15);
    blit_sdf_icon(fb, 108, 268, upgrade_icon_up_34, 34, 0);

    char vtag[40];
    format_version_tag(vtag, sizeof(vtag), h->version);
    draw_text_line(fb, 164, 248, 316, 38, 27, vtag, EPD_DRAW_ALIGN_LEFT, 0, 14, false);

    char meta[96];
    if (h->date[0]) {
        snprintf(meta, sizeof(meta), ui_tr("最近一次 OTA 升级 · %s"), h->date);
    } else {
        snprintf(meta, sizeof(meta), "%s", ui_tr("最近一次 OTA 升级"));
    }
    draw_text_line(fb, 164, 292, 326, 32, 18, meta, EPD_DRAW_ALIGN_LEFT, 5, 14, false);

    const bool running_match = view->running_version && !strcmp(h->version, view->running_version);
    ui_fill_round_rect_raw(fb, (EpdRect){502, 250, 116, 36}, 18, UI_GRAY_BLACK);
    draw_text_line(fb, 560, 268, 104, 28, 17, running_match ? "当前运行" : "上次升级",
                   EPD_DRAW_ALIGN_CENTER, 15, 0, false);

    draw_text_line(fb, 50, 378, 580, 32, 20, "本次升级包含以下改进", EPD_DRAW_ALIGN_LEFT, 5, 15, false);
    draw_soft_card(fb, (EpdRect){CARD_X, 404, CARD_W, 474}, CARD_RADIUS, 15, 7);
    draw_wrapped_notes(fb, 66, 434, 552, 9, 22, 35, h->notes, 1);

    ui_fill_rect_fast((EpdRect){66, 774, 552, 2}, gray4_to_8(13), fb);
    draw_text_line(fb, 66, 808, 552, 32, 18,
                   h->signed_verified ? "固件通道：mogo-e4p 稳定通道" : "固件通道：官网更新清单",
                   EPD_DRAW_ALIGN_LEFT, 5, 15, false);
    draw_text_line(fb, 66, 844, 552, 32, 18,
                   h->signed_verified ? "签名校验：ECDSA P-256 官方签名已通过" : "校验方式：SHA-256 完整性校验",
                   EPD_DRAW_ALIGN_LEFT, 5, 15, false);

    draw_pill_btn(fb, (EpdRect){HIST_BACK_X, HIST_BACK_Y, HIST_BACK_W, HIST_BACK_H},
                  23, "返回系统升级", false, false);
}

/* ---- 公开绘制与命中入口 / Public render and hit-test entry points ---- */

void ui_upgrade_view_draw(uint8_t *fb, const ui_upgrade_view_t *view,
                          ui_upgrade_progress_state_t *progress) {
    if (!fb || !view) return;
    if (view->mode == UI_UPGRADE_VIEW_HISTORY && view->history && view->history->valid) {
        draw_history_view(fb, view);
        return;
    }
    if (view->mode == UI_UPGRADE_VIEW_CONFIRM) {
        draw_confirm_view(fb, view);
        return;
    }

    const pico_update_status_t *st = view->status;
    const pico_update_state_t state = st ? st->state : PICO_UPDATE_IDLE;
    const bool downloading = (state == PICO_UPDATE_DOWNLOADING);
    const char *ver = view->running_version ? view->running_version : "";

    const unsigned char *emblem_icon = upgrade_icon_check_48;
    switch (state) {
        case PICO_UPDATE_AVAILABLE: emblem_icon = upgrade_icon_up_48; break;
        case PICO_UPDATE_DOWNLOADING: emblem_icon = upgrade_icon_download_48; break;
        case PICO_UPDATE_CHECKING: emblem_icon = upgrade_icon_sync_48; break;
        case PICO_UPDATE_FAILED: emblem_icon = upgrade_icon_alert_48; break;
        default: emblem_icon = upgrade_icon_check_48; break;
    }
    draw_hero_emblem(fb, HERO_CX, HERO_MAIN_CY, 56, 44, emblem_icon, state == PICO_UPDATE_AVAILABLE);

    char title[80];
    if (downloading && st && st->release.version[0]) {
        snprintf(title, sizeof(title), ui_tr("正在下载 %s"), st->release.version);
    } else if (state == PICO_UPDATE_AVAILABLE && st && st->release.version[0]) {
        snprintf(title, sizeof(title), ui_tr("发现新版本 %s"), st->release.version);
    } else if (state == PICO_UPDATE_READY && st && st->release.version[0]) {
        snprintf(title, sizeof(title), ui_tr("校验通过 %s"), st->release.version);
    } else {
        format_version_tag(title, sizeof(title), ver);
    }
    draw_text_line(fb, HERO_CX, 344, 612, 48, 36, title, EPD_DRAW_ALIGN_CENTER, 0, 15, true);

    char sub_buf[128];
    const char *detail = NULL;
    const char *action_label = "检查系统更新";
    bool strong = true;
    bool disabled = false;
    uint8_t detail_ink = 5;

    switch (state) {
        case PICO_UPDATE_CHECKING:
            detail = ui_tr("正在连接更新服务…");
            action_label = "取消检查";
            strong = false;
            break;
        case PICO_UPDATE_LATEST:
            if (view->build_date && view->build_date[0]) {
                snprintf(sub_buf, sizeof(sub_buf), ui_tr("已是最新系统版本 · 构建 %s"), view->build_date);
                detail = sub_buf;
            } else {
                detail = ui_tr("已是最新系统版本");
            }
            break;
        case PICO_UPDATE_AVAILABLE:
            snprintf(sub_buf, sizeof(sub_buf), ui_tr("当前版本 %s · 可查看更新内容"), ver);
            detail = sub_buf;
            action_label = "查看新版本";
            break;
        case PICO_UPDATE_DOWNLOADING:
            detail = ui_tr("短暂断网将自动重连并续传");
            break;
        case PICO_UPDATE_READY:
            detail = view->signed_build
                ? ui_tr("官方签名已验证，即将重启进入新版本…")
                : ui_tr("校验已通过，即将重启进入新版本…");
            action_label = "准备重启…";
            strong = false;
            disabled = true;
            detail_ink = 4;
            break;
        case PICO_UPDATE_FAILED:
            detail = (st && st->message[0]) ? st->message : ui_tr("检查更新失败，请稍后重试");
            action_label = "重新检查";
            detail_ink = 3;
            break;
        case PICO_UPDATE_CANCELLED:
            detail = ui_tr("已取消，当前版本保持不变");
            break;
        default:
            if (view->build_date && view->build_date[0]) {
                snprintf(sub_buf, sizeof(sub_buf), ui_tr("mogo-e4p 稳定通道 · 构建 %s"), view->build_date);
                detail = sub_buf;
            } else {
                detail = ui_tr("检查官网新版本");
            }
            break;
    }
    draw_text_line(fb, HERO_CX, 386, 612, 36, 20, detail, EPD_DRAW_ALIGN_CENTER, detail_ink, 15, false);

    if (downloading) {
        draw_download_card(fb, st, progress);
    } else {
        draw_pill_btn(fb, (EpdRect){CTA_X, CTA_Y, CTA_W, CTA_H}, 24, action_label, strong, disabled);
    }

    draw_history_card(fb, view->history, downloading);
    draw_auto_card(fb, downloading ? AUTO_DL_CARD_Y : AUTO_CARD_Y, view->auto_ota);
}

static bool hit_xy(EpdRect r, int x, int y) {
    return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
}

ui_upgrade_action_t ui_upgrade_view_hit(const ui_upgrade_view_t *view, int x, int y) {
    if (!view) return UI_UPGRADE_ACT_NONE;
    if (view->mode == UI_UPGRADE_VIEW_HISTORY) {
        return hit_xy((EpdRect){HIST_BACK_X, HIST_BACK_Y, HIST_BACK_W, HIST_BACK_H}, x, y)
            ? UI_UPGRADE_ACT_CLOSE_HISTORY : UI_UPGRADE_ACT_NONE;
    }
    if (view->mode == UI_UPGRADE_VIEW_CONFIRM) {
        if (hit_xy(ui_upgrade_confirm_button_rect(view->confirm_online, true), x, y))
            return UI_UPGRADE_ACT_CONFIRM_START;
        if (hit_xy(ui_upgrade_confirm_button_rect(view->confirm_online, false), x, y))
            return UI_UPGRADE_ACT_CONFIRM_LATER;
        return UI_UPGRADE_ACT_NONE;
    }

    const pico_update_state_t state = view->status ? view->status->state : PICO_UPDATE_IDLE;
    const bool busy = view->status && view->status->busy;
    const bool downloading = (state == PICO_UPDATE_DOWNLOADING);

    if (hit_xy((EpdRect){CARD_X, downloading ? AUTO_DL_CARD_Y : AUTO_CARD_Y, CARD_W, AUTO_CARD_H}, x, y)) {
        return UI_UPGRADE_ACT_TOGGLE_AUTO;
    }
    if (view->history && view->history->valid &&
        hit_xy((EpdRect){CARD_X, downloading ? HIST_COMPACT_CARD_Y : HIST_CARD_Y,
                         CARD_W, downloading ? HIST_COMPACT_CARD_H : HIST_CARD_H}, x, y)) {
        return UI_UPGRADE_ACT_OPEN_HISTORY;
    }
    if (downloading) {
        // 给取消按钮留出略宽触控容差 / Slightly generous touch target around Cancel button
        return hit_xy((EpdRect){440, 528, 184, 72}, x, y) ? UI_UPGRADE_ACT_CANCEL : UI_UPGRADE_ACT_NONE;
    }
    if (!hit_xy((EpdRect){CTA_X, CTA_Y, CTA_W, CTA_H}, x, y)) return UI_UPGRADE_ACT_NONE;
    if (state == PICO_UPDATE_READY) return UI_UPGRADE_ACT_NONE;
    if (busy || state == PICO_UPDATE_CHECKING) return UI_UPGRADE_ACT_CANCEL;
    if (state == PICO_UPDATE_AVAILABLE) return UI_UPGRADE_ACT_OPEN_CONFIRM;
    return UI_UPGRADE_ACT_CHECK;
}
