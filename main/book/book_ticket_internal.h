/*
 * 中文：阅读票根内部数据快照与多样式绘制接口，供 book_ticket.c 与 book_ticket_styles.c 共用。
 * English: Internal reading-ticket data snapshot and multi-style renderer entry shared by book_ticket.c and book_ticket_styles.c.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "book_cover.h"
#include "book_excerpt.h"

typedef struct {
    char title[256];
    char author[128];
    char excerpt[BOOK_EXCERPT_CAP];
    bool has_progress;
    unsigned chapter;           ///< 1-based 显示章次 / 1-based display chapter number
    unsigned pct;               ///< 0..100 阅读进度百分比 / Reading progress percent
    bool has_date;
    int year;
    int month;
    int mday;
    char date_str[16];          ///< 例如 2026.12.19；无时钟为空 / e.g. 2026.12.19; empty without clock
    char date_compact[16];      ///< 例如 2026-1219 / e.g. 2026-1219
    bool has_today;
    unsigned long long today_min;
    unsigned today_turns;
    unsigned long long total_hours;
    unsigned long long total_min;
    unsigned total_turns;
    bool has_days;
    uint32_t recent_days[30];   ///< 近 30 日实测阅读秒数 / Measured reading seconds for last 30 days
    const uint8_t *cover_gray;  ///< 灰阶封面（高清内嵌封面或 176×240 缓存），可为空 / Grayscale cover or NULL
    unsigned cover_w;           ///< cover_gray 像素宽度（0 表示 BOOK_COVER_W）/ Cover width in pixels (0 = BOOK_COVER_W)
    unsigned cover_h;           ///< cover_gray 像素高度（0 表示 BOOK_COVER_H）/ Cover height in pixels (0 = BOOK_COVER_H)
    bool cover_background;      ///< 是否已铺设全屏封面底 / Whether full-screen cover background was painted
    uint8_t contrast;           ///< 系统灰阶对比度 100..140 / System grayscale contrast
} book_ticket_data_t;

/// 按指定样式编号（0..10）绘制阅读票根；超界回退为典藏邮票（0）。
/// Paint one of the 11 ticket styles (0..10); out-of-range IDs fall back to style 0 (classic stamp).
void book_ticket_style_draw(uint8_t *fb, uint8_t style, const book_ticket_data_t *data);
