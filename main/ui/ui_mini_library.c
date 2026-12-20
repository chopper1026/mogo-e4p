/* SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * 中文：迷你书库纯绘制与共用命中几何（兼容 684×472 扇页及 Bento 2×2/2×1/1×2/1×1 四种尺寸）；不分配内存、不访问书源。
 * English: Pure mini-library drawing and shared hit geometry (legacy 684x472 fan-deck and Bento 2x2/2x1/1x2/1x1 sizes), without allocation or source IO. */
#include "../ui/ui_locale.h"
#include "ui_mini_library.h"
#include "ui_home_grid.h"
#include "ui_kit.h"
#include "ui_home_card.h"
#include "ui_nav_layout.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CARD_W 174
#define CARD_H 218

typedef struct { int x, y, c, s; } card_t;

static int offset(unsigned i, unsigned selected, unsigned count) {
    int d = (int)((i + count - selected) % count);
    return d > (int)count / 2 ? d - (int)count : d;
}

static bool is_legacy_mini_region(EpdRect r) {
    return r.x == 0 && r.width == 684 && r.height == 472 && r.y >= 0 && r.y + 472 <= UI_NAV_TOP;
}

static card_t geometry(EpdRect r, unsigned i, unsigned count, unsigned selected, ui_mini_library_frame_t f) {
    static const int sine[] = {0, 18, 36, 54, 71, 89, 107, 125, 143, 160, 178};
    int old = offset(i, f.from < count ? f.from : selected, count), now = offset(i, selected, count);
    int d = (old * (256 - (int)f.progress) + now * (int)f.progress) * (int)f.spread / 256;
    int angle = d * 5 / 256, a = abs(angle);
    int cx = r.x + r.width / 2;
    int cy = r.y + (is_legacy_mini_region(r) ? 184 : 176);
    int step = is_legacy_mini_region(r) ? 105 : 94;
    return (card_t){cx + d * step / 256, cy + abs(d) * 6 / 256 + (256 - (int)f.spread) * 12 / 256,
                    1024 - sine[a] * sine[a] / 2048, angle < 0 ? -sine[a] : sine[a]};
}

static void inverse(card_t c, int x, int y, int *u, int *v) {
    int dx = x - c.x, dy = y - c.y;
    *u = (dx * c.c + dy * c.s) / 1024 + CARD_W / 2;
    *v = (-dx * c.s + dy * c.c) / 1024 + CARD_H / 2;
}

static bool inside(EpdRect r, int x, int y) {
    return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
}

static void text(uint8_t *fb, int x, int y, int px, const char *s, enum EpdFontFlags align) {
    ui_text_fixed_vc(fb, x, y, px, s, align, false);
}

static void fitted(uint8_t *fb, int x, int y, int px, const char *value, int width, enum EpdFontFlags align) {
    char shown[196];
    snprintf(shown, sizeof(shown), "%s", ui_tr(value));
    bool clipped = false;
    while (*shown && ui_text_fixed_width_px(px, shown) + (clipped ? ui_text_fixed_width_px(px, "...") : 0) > width) {
        size_t n = strlen(shown) - 1;
        while (n && ((unsigned char)shown[n] & 192) == 128) --n;
        shown[n] = 0;
        clipped = true;
    }
    if (clipped) strcat(shown, "...");
    text(fb, x, y, px, shown, align);
}

static void draw_upright_cover(uint8_t *fb, EpdRect box, const home_library_cover_t *cover,
                               const char *title, bool chosen) {
    if (box.width < 12 || box.height < 12) return;
    ui_fill_rect_fast((EpdRect){box.x + 3, box.y + 3, box.width, box.height}, 0xB0, fb);
    ui_fill_rect_fast(box, 255, fb);
    ui_draw_round_rect_raw(fb, box, 0, 0);
    ui_draw_round_rect_raw(fb, ui_inset_rect(box, 1), 0, 0);
    if (cover && cover->pixels && cover->width > 0 && cover->height > 0) {
        int max_w = box.width - 6, max_h = box.height - 6;
        int iw = max_w, ih = max_h;
        if (cover->width * (unsigned)ih > cover->height * (unsigned)iw) {
            ih = (int)((unsigned)cover->height * (unsigned)iw / cover->width);
        } else {
            iw = (int)((unsigned)cover->width * (unsigned)ih / cover->height);
        }
        if (iw < 1) iw = 1;
        if (ih < 1) ih = 1;
        int ox = box.x + (box.width - iw) / 2;
        int oy = box.y + (box.height - ih) / 2;
        for (int dy = 0; dy < ih; ++dy) {
            unsigned sy = (unsigned)dy * cover->height / (unsigned)ih;
            for (int dx = 0; dx < iw; ++dx) {
                unsigned sx = (unsigned)dx * cover->width / (unsigned)iw;
                uint8_t gray = cover->fast
                    ? (cover->pixels[sy * ((cover->width + 7u) / 8u) + sx / 8u] & (1u << (sx & 7u)) ? 255 : 0)
                    : cover->pixels[sy * cover->width + sx];
                epd_draw_pixel(ox + dx, oy + dy, gray, fb);
            }
        }
    } else {
        ui_fill_rect_fast((EpdRect){box.x + 6, box.y + 2, 1, box.height - 4}, 0x60, fb);
        ui_fill_rect_fast((EpdRect){box.x + 14, box.y + 20, box.width - 24, 2}, 0x80, fb);
        ui_fill_rect_fast((EpdRect){box.x + 14, box.y + box.height - 20, box.width - 24, 1}, 0x80, fb);
        if (title && *title) {
            fitted(fb, box.x + box.width / 2, box.y + box.height / 2, box.width >= 110 ? 20 : 17,
                   title, box.width - 18, EPD_DRAW_ALIGN_CENTER);
        }
    }
    if (chosen) {
        ui_fill_rect_fast((EpdRect){box.x + box.width - 18, box.y + 2, 10, 14}, 0, fb);
    }
}

static void card(uint8_t *fb, card_t c, const home_library_cover_t *cover, bool chosen, bool motion, unsigned index) {
    int iw = CARD_W - 8, ih = CARD_H - 8;
    if (cover && cover->pixels) {
        if (cover->width * (unsigned)ih > cover->height * (unsigned)iw) ih = cover->height * iw / cover->width;
        else iw = cover->width * ih / cover->height;
    }
    for (int y = c.y - 126; y <= c.y + 130; ++y) {
        for (int x = c.x - 110; x <= c.x + 114; ++x) {
            int u, v;
            inverse(c, x, y, &u, &v);
            if (u < 0 || u >= CARD_W + 4 || v < 0 || v >= CARD_H + 4) continue;
            uint8_t gray = 255;
            if (u >= CARD_W || v >= CARD_H) gray = (u == CARD_W + 3 || v == CARD_H + 3) ? 0 : 255;
            else if (u < 2 || v < 2 || u >= CARD_W - 2 || v >= CARD_H - 2 || u == 7) gray = 0;
            else if (cover && cover->pixels && u >= (CARD_W - iw) / 2 && u < (CARD_W + iw) / 2 &&
                     v >= (CARD_H - ih) / 2 && v < (CARD_H + ih) / 2) {
                unsigned sx = (unsigned)(u - (CARD_W - iw) / 2) * cover->width / iw;
                unsigned sy = (unsigned)(v - (CARD_H - ih) / 2) * cover->height / ih;
                gray = cover->fast
                    ? (cover->pixels[sy * ((cover->width + 7) / 8) + sx / 8] & (1u << (sx & 7)) ? 255 : 0)
                    : cover->pixels[sy * cover->width + sx];
                if (motion) gray = gray >= 144 ? 255 : 0;
            } else if (!cover || !cover->pixels) {
                // 等封面时以纸页线条呈现，书名始终在扇列下方。/ Paper lines while artwork loads; the title always remains below the deck.
                if ((v == 44 || v == 46 || v == 170) && u > 20 && u < CARD_W - 16) gray = 0;
                if (v > 72 && v < 145 && ((u + v + (int)index * 17) % 61 < 2)) gray = 0;
            }
            if (chosen && u >= CARD_W - 27 && u < CARD_W - 15 && v < 25 && (v < 19 || abs(u - (CARD_W - 21)) > v - 19))
                gray = 0;
            epd_draw_pixel(x, y, gray, fb);
        }
    }
}

/* ---- Bento 紧凑尺寸共用几何 / Bento Compact Size Shared Geometry ---- */

static unsigned mini_strip_visible_count(const home_library_view_t *v) {
    if (!v || !v->count) return 0;
    return v->count > 4u ? 4u : v->count;
}

static EpdRect mini_strip_cover_rect(EpdRect r, unsigned idx, unsigned vis_count) {
    const int cw = 98, ch = 132, gap = 28;
    int total_w = (int)vis_count * cw + ((int)vis_count - 1) * gap;
    int start_x = r.x + (r.width - total_w) / 2;
    return (EpdRect){start_x + (int)idx * (cw + gap), r.y + 62, cw, ch};
}

static EpdRect mini_1x1_action_rect(EpdRect r) {
    return (EpdRect){r.x + r.width - 54, r.y + 10, 44, 44};
}

static EpdRect mini_1x2_cover_rect(EpdRect r) {
    return (EpdRect){r.x + (r.width - 154) / 2, r.y + 78, 154, 206};
}

static EpdRect mini_1x2_prev_rect(EpdRect r) {
    return (EpdRect){r.x + 18, r.y + r.height - 58, 72, 42};
}

static EpdRect mini_1x2_next_rect(EpdRect r) {
    return (EpdRect){r.x + r.width - 90, r.y + r.height - 58, 72, 42};
}

static EpdRect mini_1x2_shuffle_rect(EpdRect r) {
    return (EpdRect){r.x + r.width - 56, r.y + 12, 44, 44};
}

static void draw_bento_mini_library(uint8_t *fb, EpdRect slot, const home_library_view_t *v, ui_mini_library_frame_t f) {
    const ui_home_card_size_t sz = ui_home_card_size_for_rect(slot);
    const EpdRect r = ui_home_card_begin(fb, slot);
    const int left = r.x, top = r.y, w = r.width;

    if (sz == UI_HOME_SIZE_1X1) {
        text(fb, left + 20, top + 30, 23, v->recent ? "最近书匣" : "随机荐书", EPD_DRAW_ALIGN_LEFT);
        EpdRect act = mini_1x1_action_rect(r);
        if (v->count > 0) {
            ui_draw_icon(fb, act.x + act.width / 2, act.y + act.height / 2, 22,
                         v->recent ? UI_ICON_CHEVRON_RIGHT : UI_ICON_REFRESH_CW, 0);
        }
        if (v->count) {
            unsigned sel = v->selected < v->count ? v->selected : 0u;
            const book_mini_item_t *b = &v->books[sel];
            EpdRect cov = {left + 20, top + 60, 92, 130};
            draw_upright_cover(fb, cov, v->covers ? &v->covers[sel] : NULL, b->title, false);
            int tx = left + 126, tw = w - 144;
            fitted(fb, tx, top + 86, 22, b->title, tw, EPD_DRAW_ALIGN_LEFT);
            if (b->author[0]) fitted(fb, tx, top + 120, 19, b->author, tw, EPD_DRAW_ALIGN_LEFT);
            char meta[48];
            if (b->has_progress) snprintf(meta, sizeof(meta), ui_tr("已读 %u%%"), b->pct);
            else snprintf(meta, sizeof(meta), "%s", ui_tr("点击开读"));
            fitted(fb, tx, top + 166, 19, meta, tw, EPD_DRAW_ALIGN_LEFT);
        } else {
            ui_draw_icon(fb, left + w / 2, top + 104, 34, UI_ICON_BOOK_OPEN, 0);
            fitted(fb, left + w / 2, top + 152, 20, v->loading ? "整理中…" : "暂无书籍", w - 36, EPD_DRAW_ALIGN_CENTER);
        }
        ui_home_card_end(fb, slot);
        return;
    }

    if (sz == UI_HOME_SIZE_2X1) {
        text(fb, left + 22, top + 30, 26, "迷你书库", EPD_DRAW_ALIGN_LEFT);
        text(fb, left + w - 246, top + 30, 21, "随机", EPD_DRAW_ALIGN_CENTER);
        text(fb, left + w - 156, top + 30, 21, "最近", EPD_DRAW_ALIGN_CENTER);
        ui_fill_rect_fast((EpdRect){v->recent ? left + w - 178 : left + w - 268, top + 46, 44, 2}, 0, fb);
        if (!v->recent) {
            ui_draw_icon(fb, left + w - 98, top + 30, 20, UI_ICON_REFRESH_CW, 0);
            text(fb, left + w - 22, top + 30, 20, "换一批", EPD_DRAW_ALIGN_RIGHT);
        }
        unsigned vis = mini_strip_visible_count(v);
        if (vis > 0) {
            for (unsigned i = 0; i < vis; ++i) {
                EpdRect box = mini_strip_cover_rect(r, i, vis);
                draw_upright_cover(fb, box, v->covers ? &v->covers[i] : NULL, v->books[i].title, i == v->selected);
            }
        } else {
            ui_draw_icon(fb, left + w / 2, top + 114, 38, UI_ICON_BOOK_OPEN, 0);
            fitted(fb, left + w / 2, top + 164, 22,
                   v->loading ? "正在整理书匣" : v->recent ? "还没有阅读记录" : "将图书放入书架，即可在这里挑选",
                   w - 48, EPD_DRAW_ALIGN_CENTER);
        }
        ui_home_card_end(fb, slot);
        return;
    }

    if (sz == UI_HOME_SIZE_1X2) {
        text(fb, left + 20, top + 32, 26, "迷你书库", EPD_DRAW_ALIGN_LEFT);
        if (!v->recent) {
            EpdRect sh = mini_1x2_shuffle_rect(r);
            ui_draw_icon(fb, sh.x + sh.width / 2, sh.y + sh.height / 2, 24, UI_ICON_REFRESH_CW, 0);
        }
        if (v->count) {
            unsigned sel = v->selected < v->count ? v->selected : 0u;
            const book_mini_item_t *b = &v->books[sel];
            EpdRect cov = mini_1x2_cover_rect(r);
            draw_upright_cover(fb, cov, v->covers ? &v->covers[sel] : NULL, b->title, true);
            fitted(fb, left + w / 2, top + 318, 25, b->title, w - 36, EPD_DRAW_ALIGN_CENTER);
            char meta[96];
            if (b->has_progress) snprintf(meta, sizeof(meta), ui_tr("%s%s已读 %u%%"), b->author, b->author[0] ? " · " : "", b->pct);
            else snprintf(meta, sizeof(meta), ui_tr("%s%s还未翻开"), b->author, b->author[0] ? " · " : "");
            fitted(fb, left + w / 2, top + 354, 20, meta, w - 36, EPD_DRAW_ALIGN_CENTER);

            EpdRect prev = mini_1x2_prev_rect(r);
            EpdRect next = mini_1x2_next_rect(r);
            ui_draw_round_rect_raw(fb, prev, 12, v->count > 1 ? 0x40 : 0xC0);
            ui_draw_round_rect_raw(fb, next, 12, v->count > 1 ? 0x40 : 0xC0);
            ui_draw_icon(fb, prev.x + prev.width / 2, prev.y + prev.height / 2, 20, UI_ICON_CHEVRON_LEFT, v->count > 1 ? 0 : 0xB0);
            ui_draw_icon(fb, next.x + next.width / 2, next.y + next.height / 2, 20, UI_ICON_CHEVRON_RIGHT, v->count > 1 ? 0 : 0xB0);
            char idx_s[16];
            snprintf(idx_s, sizeof(idx_s), "%02u / %02u", sel + 1u, v->count);
            text(fb, left + w / 2, prev.y + prev.height / 2, 20, idx_s, EPD_DRAW_ALIGN_CENTER);
        } else {
            ui_draw_icon(fb, left + w / 2, top + 186, 46, UI_ICON_BOOK_OPEN, 0);
            fitted(fb, left + w / 2, top + 248, 23, v->loading ? "正在整理书匣" : "暂无书籍", w - 36, EPD_DRAW_ALIGN_CENTER);
        }
        ui_home_card_end(fb, slot);
        return;
    }

    // UI_HOME_SIZE_2X2 (628x452 Bento card with 5-book fan deck)
    const int pad = 24;
    text(fb, left + pad, top + 34, 30, "迷你书库", EPD_DRAW_ALIGN_LEFT);
    text(fb, left + w - 210, top + 34, 23, "随机", EPD_DRAW_ALIGN_CENTER);
    text(fb, left + w - 88, top + 34, 23, "最近阅读", EPD_DRAW_ALIGN_CENTER);
    ui_fill_rect_fast((EpdRect){v->recent ? left + w - 134 : left + w - 234, top + 54, v->recent ? 92 : 48, 2}, 0, fb);
    char meta[164] = "";
    if (v->count) {
        for (int depth = 2; depth >= 0; --depth) {
            for (unsigned i = 0; i < v->count; ++i) {
                if (abs(offset(i, v->selected, v->count)) == depth) {
                    card(fb, geometry(r, i, v->count, v->selected, f),
                         v->covers ? &v->covers[i] : NULL, i == v->selected, f.motion, i);
                }
            }
        }
        if (!v->covers || !v->covers[v->selected].pixels) {
            fitted(fb, left + w / 2, top + 166, 22, v->books[v->selected].title, 140, EPD_DRAW_ALIGN_CENTER);
        }
        for (unsigned i = 0; i < v->count; ++i) {
            int cx = left + w / 2 + ((int)i * 2 - (int)v->count + 1) * 34;
            char n[16];
            snprintf(n, sizeof(n), "%02u", i + 1);
            text(fb, cx, top + 322, 22, n, EPD_DRAW_ALIGN_CENTER);
            if (i == v->selected) ui_fill_rect_fast((EpdRect){cx - 12, top + 340, 24, 3}, 0, fb);
        }
        const book_mini_item_t *b = &v->books[v->selected];
        fitted(fb, left + pad, top + 370, 31, b->title, w - pad * 2, EPD_DRAW_ALIGN_LEFT);
        if (b->has_progress) snprintf(meta, sizeof(meta), ui_tr("%s%s已读 %u%%"), b->author, b->author[0] ? " · " : "", b->pct);
        else snprintf(meta, sizeof(meta), ui_tr("%s%s还未翻开"), b->author, b->author[0] ? " · " : "");
    } else {
        ui_draw_icon(fb, left + w / 2, top + 162, 50, UI_ICON_BOOK_OPEN, 0);
        text(fb, left + w / 2, top + 228, 28, v->loading ? "正在整理书匣" : v->recent ? "还没有阅读记录" : "书匣等你放入第一本书", EPD_DRAW_ALIGN_CENTER);
        text(fb, left + w / 2, top + 272, 22, v->recent ? "先去书架打开一本书" : "将图书放入书架，即可在这里挑选", EPD_DRAW_ALIGN_CENTER);
    }
    const char *detail = v->notice && *v->notice ? v->notice : v->loading ? "正在整理书架..." : meta;
    if (*detail) fitted(fb, left + pad, top + 414, 22, detail, v->recent ? w - pad * 2 : w - pad * 2 - 124, EPD_DRAW_ALIGN_LEFT);
    if (!v->recent) {
        ui_draw_icon(fb, left + w - 114, top + 414, 22, UI_ICON_REFRESH_CW, 0);
        text(fb, left + w - pad, top + 414, 22, "换一批", EPD_DRAW_ALIGN_RIGHT);
    }
    ui_home_card_end(fb, slot);
}

void ui_mini_library_draw(uint8_t *fb, EpdRect r, const home_library_view_t *v, ui_mini_library_frame_t f) {
    if (!fb || !v || v->count > 5u || r.width < 200 || r.height < 160 || r.x < 0 || r.y < 0 ||
        r.x + r.width > 684 || r.y + r.height > UI_NAV_TOP) return;
    if (!is_legacy_mini_region(r)) {
        draw_bento_mini_library(fb, r, v, f);
        return;
    }
    ui_fill_rect_fast(r, 255, fb);
    ui_draw_separator(fb, r.y, 36, 612, 144);
    text(fb, 36, r.y + 38, 32, "迷你书库", EPD_DRAW_ALIGN_LEFT);
    text(fb, 432, r.y + 38, 24, "随机", EPD_DRAW_ALIGN_CENTER);
    text(fb, 582, r.y + 38, 24, "最近阅读", EPD_DRAW_ALIGN_CENTER);
    ui_fill_rect_fast((EpdRect){v->recent ? 534 : 408, r.y + 60, v->recent ? 96 : 48, 2}, 0, fb);
    char meta[164] = "";
    if (v->count) {
        for (int depth = 2; depth >= 0; --depth) {
            for (unsigned i = 0; i < v->count; ++i) {
                if (abs(offset(i, v->selected, v->count)) == depth) {
                    card(fb, geometry(r, i, v->count, v->selected, f),
                         v->covers ? &v->covers[i] : NULL, i == v->selected, f.motion, i);
                }
            }
        }
        if (!v->covers || !v->covers[v->selected].pixels) {
            fitted(fb, 342, r.y + 170, 24, v->books[v->selected].title, 140, EPD_DRAW_ALIGN_CENTER);
        }
        for (unsigned i = 0; i < v->count; ++i) {
            int x = r.x + 342 + ((int)i * 2 - (int)v->count + 1) * 36;
            char n[16];
            snprintf(n, sizeof(n), "%02u", i + 1);
            text(fb, x, r.y + 336, 23, n, EPD_DRAW_ALIGN_CENTER);
            if (i == v->selected) ui_fill_rect_fast((EpdRect){x - 12, r.y + 355, 24, 3}, 0, fb);
        }
        const book_mini_item_t *b = &v->books[v->selected];
        fitted(fb, 36, r.y + 386, 34, b->title, 612, EPD_DRAW_ALIGN_LEFT);
        if (b->has_progress) snprintf(meta, sizeof(meta), ui_tr("%s%s已读 %u%%"), b->author, b->author[0] ? " · " : "", b->pct);
        else snprintf(meta, sizeof(meta), ui_tr("%s%s还未翻开"), b->author, b->author[0] ? " · " : "");
    } else {
        ui_draw_icon(fb, 342, r.y + 168, 54, UI_ICON_BOOK_OPEN, 0);
        text(fb, 342, r.y + 237, 30, v->loading ? "正在整理书匣" : v->recent ? "还没有阅读记录" : "书匣等你放入第一本书", EPD_DRAW_ALIGN_CENTER);
        text(fb, 342, r.y + 282, 23, v->recent ? "先去书架打开一本书" : "将图书放入书架，即可在这里挑选", EPD_DRAW_ALIGN_CENTER);
    }
    // 留空导航上方不可全像素整理的末24行。/ Keep changing ink above the final 24 rows protected from full-pixel cleanup.
    const char *detail = v->notice && *v->notice ? v->notice : v->loading ? "正在整理书架..." : meta;
    if (*detail) fitted(fb, 36, r.y + 430, 24, detail, v->recent ? 612 : 478, EPD_DRAW_ALIGN_LEFT);
    if (!v->recent) {
        ui_draw_icon(fb, 550, r.y + 430, 24, UI_ICON_REFRESH_CW, 0);
        text(fb, 648, r.y + 430, 23, "换一批", EPD_DRAW_ALIGN_RIGHT);
    }
}

ui_mini_hit_t ui_mini_library_hit(EpdRect r, const home_library_view_t *v, int x, int y) {
    if (!v || !inside(r, x, y)) return (ui_mini_hit_t){0};
    if (!is_legacy_mini_region(r)) {
        const ui_home_card_size_t sz = ui_home_card_size_for_rect(r);
        r = ui_home_card_face_rect(r);
        if (sz == UI_HOME_SIZE_1X1) {
            if (!v->count || v->count > 5u) return (ui_mini_hit_t){0};
            if (inside(mini_1x1_action_rect(r), x, y)) {
                if (!v->recent) return (ui_mini_hit_t){UI_MINI_SHUFFLE, 0};
                return v->count > 1u ? (ui_mini_hit_t){UI_MINI_SELECT, (v->selected + 1u) % v->count} : (ui_mini_hit_t){0};
            }
            return (ui_mini_hit_t){UI_MINI_OPEN, v->selected < v->count ? v->selected : 0u};
        }
        if (sz == UI_HOME_SIZE_2X1) {
            if (inside((EpdRect){r.x + r.width - 284, r.y + 6, 76, 48}, x, y)) return (ui_mini_hit_t){UI_MINI_RANDOM, 0};
            if (inside((EpdRect){r.x + r.width - 196, r.y + 6, 78, 48}, x, y)) return (ui_mini_hit_t){UI_MINI_RECENT, 0};
            if (!v->recent && inside((EpdRect){r.x + r.width - 116, r.y + 6, 108, 48}, x, y))
                return (ui_mini_hit_t){UI_MINI_SHUFFLE, 0};
            unsigned vis = mini_strip_visible_count(v);
            for (unsigned i = 0; i < vis; ++i) {
                if (inside(mini_strip_cover_rect(r, i, vis), x, y)) return (ui_mini_hit_t){UI_MINI_OPEN, i};
            }
            return (ui_mini_hit_t){0};
        }
        if (sz == UI_HOME_SIZE_1X2) {
            if (!v->recent && inside(mini_1x2_shuffle_rect(r), x, y)) return (ui_mini_hit_t){UI_MINI_SHUFFLE, 0};
            if (!v->count || v->count > 5u) return (ui_mini_hit_t){0};
            if (v->count > 1u && inside(mini_1x2_prev_rect(r), x, y))
                return (ui_mini_hit_t){UI_MINI_SELECT, (v->selected + v->count - 1u) % v->count};
            if (v->count > 1u && inside(mini_1x2_next_rect(r), x, y))
                return (ui_mini_hit_t){UI_MINI_SELECT, (v->selected + 1u) % v->count};
            if (inside(mini_1x2_cover_rect(r), x, y) || (y >= r.y + 284 && y < r.y + r.height - 64))
                return (ui_mini_hit_t){UI_MINI_OPEN, v->selected < v->count ? v->selected : 0u};
            return (ui_mini_hit_t){0};
        }
        // UI_HOME_SIZE_2X2 (628x452 Bento card)
        if (inside((EpdRect){r.x + r.width - 256, r.y + 8, 92, 54}, x, y)) return (ui_mini_hit_t){UI_MINI_RANDOM, 0};
        if (inside((EpdRect){r.x + r.width - 156, r.y + 8, 138, 54}, x, y)) return (ui_mini_hit_t){UI_MINI_RECENT, 0};
        if (!v->recent && inside((EpdRect){r.x + r.width - 134, r.y + 392, 122, 46}, x, y))
            return (ui_mini_hit_t){UI_MINI_SHUFFLE, 0};
        if (!v->count || v->count > 5u) return (ui_mini_hit_t){0};
        for (unsigned i = 0; i < v->count; ++i) {
            int cx = r.x + r.width / 2 + ((int)i * 2 - (int)v->count + 1) * 34;
            if (inside((EpdRect){cx - 32, r.y + 300, 64, 50}, x, y)) return (ui_mini_hit_t){UI_MINI_SELECT, i};
        }
        ui_mini_library_frame_t f = {v->selected, 256, 256, false};
        for (int depth = 0; depth <= 2; ++depth) {
            for (int i = (int)v->count - 1; i >= 0; --i) {
                if (abs(offset((unsigned)i, v->selected, v->count)) != depth) continue;
                int u, w;
                inverse(geometry(r, (unsigned)i, v->count, v->selected, f), x, y, &u, &w);
                if (u >= 0 && u < CARD_W && w >= 0 && w < CARD_H)
                    return (ui_mini_hit_t){(unsigned)i == v->selected ? UI_MINI_OPEN : UI_MINI_SELECT, (unsigned)i};
            }
        }
        return (ui_mini_hit_t){0};
    }

    if (inside((EpdRect){384, r.y + 10, 100, 58}, x, y)) return (ui_mini_hit_t){UI_MINI_RANDOM, 0};
    if (inside((EpdRect){510, r.y + 10, 150, 58}, x, y)) return (ui_mini_hit_t){UI_MINI_RECENT, 0};
    if (!v->recent && inside((EpdRect){526, r.y + 408, 134, 44}, x, y)) return (ui_mini_hit_t){UI_MINI_SHUFFLE, 0};
    if (!v->count || v->count > 5u) return (ui_mini_hit_t){0};
    for (unsigned i = 0; i < v->count; ++i) {
        int cx = 342 + ((int)i * 2 - (int)v->count + 1) * 36;
        if (inside((EpdRect){cx - 36, r.y + 313, 72, 52}, x, y)) return (ui_mini_hit_t){UI_MINI_SELECT, i};
    }
    ui_mini_library_frame_t f = {v->selected, 256, 256, false};
    for (int depth = 0; depth <= 2; ++depth) {
        for (int i = (int)v->count - 1; i >= 0; --i) {
            if (abs(offset((unsigned)i, v->selected, v->count)) != depth) continue;
            int u, w;
            inverse(geometry(r, (unsigned)i, v->count, v->selected, f), x, y, &u, &w);
            if (u >= 0 && u < CARD_W && w >= 0 && w < CARD_H)
                return (ui_mini_hit_t){(unsigned)i == v->selected ? UI_MINI_OPEN : UI_MINI_SELECT, (unsigned)i};
        }
    }
    return (ui_mini_hit_t){0};
}
