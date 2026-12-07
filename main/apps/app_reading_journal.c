/*
 * SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * 中文：全屏阅读统计控制器：月历（多月回溯与当日/本月书单）、大屏图表（热力/柱状/趋势）、
 *       书籍列表及单书统计详情（专属阅读日历与直达阅读）。
 * English: Full-screen Reading Stats controller: multi-month calendar, full-screen charts,
 *          book list and per-book detail with reading calendar and direct open.
 */
#include "app.h"
#include "app_content_open.h"
#include "app_reading_journal_mode.h"
#include "home_components.h"
#include "reading_journal.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_menu.h"
#include "ui_nav.h"
#include "ui_reading_journal.h"
#include <string.h>

extern const app_desc_t app_reading_journal;

static reading_stats_ui_state_t s_ui;
static int32_t s_opened_day;
static unsigned s_opened_today;
static uint32_t s_opened_month;

static uint32_t today_ym(const reading_journal_date_t *today) {
    return (today && today->serial) ? (uint32_t)(today->year * 100 + today->month) : 0;
}

static unsigned cal_page_count(const reading_stats_month_t *m) {
    if (!m) return 1u;
    if (!s_ui.cal_show_month_books) {
        unsigned books = reading_stats_month_totals(m, s_ui.cal_selected_day).books;
        return books ? (books + 2u) / 3u : 1u;
    }
    unsigned bcount = reading_stats_month_books(m, 0, NULL, 0);
    return bcount ? (bcount + 2u) / 3u : 1u;
}

static unsigned books_page_count(void) {
    unsigned total = app_reading_journal_model()->book_count;
    return total ? (total + 4u) / 5u : 1u;
}

static void pick_detail_day_for_month(const reading_stats_book_detail_t *detail, uint32_t ym) {
    s_ui.detail_month = ym;
    s_ui.detail_day = 1u;
    if (!detail || !detail->valid) return;
    // 默认选中该月最近一次读此书的日期。/ Default to the latest reading day of this book in ym.
    for (unsigned i = detail->day_count; i > 0; --i) {
        if (detail->days[i - 1u].month == ym) {
            s_ui.detail_day = detail->days[i - 1u].day;
            return;
        }
    }
}

static app_redraw_t step_cal_month(int delta) {
    const reading_journal_date_t *today = app_reading_journal_today();
    uint32_t t_ym = today_ym(today);
    if (!t_ym) return APP_REDRAW_NONE;
    uint32_t cur = s_ui.cal_month ? s_ui.cal_month : t_ym;
    uint32_t next = reading_stats_month_step(cur, delta);
    if (!next || next > t_ym) return APP_REDRAW_NONE;
    s_ui.cal_month = next;
    s_ui.cal_page = 0;
    app_reading_journal_select_month(next);
    reading_journal_date_t info;
    if (next == t_ym) {
        s_ui.cal_selected_day = (unsigned)today->day;
    } else if (reading_stats_month_info(next, &info)) {
        // 切入历史月时优先选中该月最后有阅读的一天，否则选月末日。
        // On a past month, prefer the last day with reading activity, otherwise the last day of the month.
        const reading_stats_month_t *m = app_reading_journal_month(next);
        unsigned pick = (unsigned)info.days;
        for (int d = info.days; d >= 1; --d) {
            if (reading_stats_month_at(m, (unsigned)d, 0)) {
                pick = (unsigned)d;
                break;
            }
        }
        s_ui.cal_selected_day = pick;
    }
    return APP_REDRAW_PAGE;
}

static app_redraw_t step_detail_month(int delta) {
    const reading_journal_date_t *today = app_reading_journal_today();
    uint32_t t_ym = today_ym(today);
    if (!t_ym) return APP_REDRAW_NONE;
    uint32_t cur = s_ui.detail_month ? s_ui.detail_month : t_ym;
    uint32_t next = reading_stats_month_step(cur, delta);
    if (!next || next > t_ym) return APP_REDRAW_NONE;
    pick_detail_day_for_month(app_reading_journal_book_detail(), next);
    return APP_REDRAW_PAGE;
}

static app_redraw_t move_page(int direction) {
    if (s_ui.tab == READING_STATS_TAB_CALENDAR) {
        const reading_stats_month_t *m = app_reading_journal_month(s_ui.cal_month);
        unsigned pages = cal_page_count(m);
        if (direction < 0 && s_ui.cal_page > 0) { --s_ui.cal_page; return APP_REDRAW_PAGE; }
        if (direction > 0 && s_ui.cal_page + 1u < pages) { ++s_ui.cal_page; return APP_REDRAW_PAGE; }
        return APP_REDRAW_NONE;
    }
    if (s_ui.tab == READING_STATS_TAB_BOOKS) {
        unsigned pages = books_page_count();
        if (direction < 0 && s_ui.book_page > 0) { --s_ui.book_page; return APP_REDRAW_PAGE; }
        if (direction > 0 && s_ui.book_page + 1u < pages) { ++s_ui.book_page; return APP_REDRAW_PAGE; }
        return APP_REDRAW_NONE;
    }
    return APP_REDRAW_NONE;
}

static void enter(app_ctx_t *ctx) {
    (void)ctx;
    (void)app_reading_journal_poll();
    const reading_journal_date_t *today = app_reading_journal_today();
    uint32_t t_ym = today_ym(today);
    memset(&s_ui, 0, sizeof(s_ui));
    s_ui.tab = READING_STATS_TAB_CALENDAR;
    s_ui.cal_month = t_ym;
    s_ui.cal_selected_day = today ? (unsigned)today->day : 0;
    s_ui.chart_style = (reading_stats_style_t)app_home_stats_style();
    s_ui.chart_metric = READING_STATS_METRIC_DURATION;
    s_ui.chart_range = READING_STATS_RANGE_14D;
    s_ui.book_sort = READING_STATS_SORT_RECENT;
    s_opened_day = today ? today->serial : 0;
    s_opened_today = s_ui.cal_selected_day;
    s_opened_month = t_ym;
    if (t_ym) app_reading_journal_select_month(t_ym);
}

void app_reading_journal_open(app_ctx_t *ctx) {
    ctx->request_app = &app_reading_journal;
}

static void render(app_ctx_t *ctx, uint8_t *fb) {
    (void)ctx;
    ui_clear_page(fb);
    ui_nav_status(fb);
    ui_reading_stats_detail(fb, &s_ui, app_reading_journal_model(),
                            app_reading_journal_month(s_ui.cal_month),
                            app_reading_journal_book_detail(),
                            app_reading_journal_today(),
                            app_reading_journal_card_ready(),
                            app_reading_journal_notice());
}

static app_redraw_t gesture(app_ctx_t *ctx, const ui_gesture_event_t *event) {
    if (event->type == UI_GESTURE_SWIPE_L || event->type == UI_GESTURE_SWIPE_R) {
        int dir = event->type == UI_GESTURE_SWIPE_L ? 1 : -1;
        if (s_ui.book_detail_open) {
            if (event->y0 >= 440 && event->y0 < 790) return step_detail_month(dir);
            return APP_REDRAW_NONE;
        }
        if (s_ui.tab == READING_STATS_TAB_CALENDAR) {
            if (event->y0 >= 300 && event->y0 < 660) return step_cal_month(dir);
            if (event->y0 >= 710 && event->y0 < UI_NAV_TOP) return move_page(dir);
        } else if (s_ui.tab == READING_STATS_TAB_BOOKS) {
            if (event->y0 >= 230 && event->y0 < UI_NAV_TOP) return move_page(dir);
        }
        return APP_REDRAW_NONE;
    }
    if (event->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;

    const reading_journal_model_t *model = app_reading_journal_model();
    const reading_stats_month_t *cal_m = app_reading_journal_month(s_ui.cal_month);
    const reading_stats_book_detail_t *detail = app_reading_journal_book_detail();
    const reading_journal_date_t *today = app_reading_journal_today();
    bool ready = app_reading_journal_card_ready();

    ui_reading_stats_hit_t hit = ui_reading_stats_hit(&s_ui, model, cal_m, detail, today, ready, event->x0, event->y0);
    switch (hit.kind) {
        case UI_STATS_HIT_HOME:
            ui_nav_request(ctx, 0);
            return APP_REDRAW_NONE;
        case UI_STATS_HIT_BACK:
            if (s_ui.book_detail_open) {
                s_ui.book_detail_open = false;
                return APP_REDRAW_PAGE;
            }
            ctx->request_return = true;
            return APP_REDRAW_NONE;
        case UI_STATS_HIT_TAB:
            if (s_ui.tab != (reading_stats_tab_t)hit.value) {
                s_ui.tab = (reading_stats_tab_t)hit.value;
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        case UI_STATS_HIT_MONTH_PREV:
            return step_cal_month(-1);
        case UI_STATS_HIT_MONTH_NEXT:
            return step_cal_month(1);
        case UI_STATS_HIT_CAL_DAY:
            if (hit.value != s_ui.cal_selected_day || s_ui.cal_show_month_books) {
                s_ui.cal_selected_day = hit.value;
                s_ui.cal_show_month_books = false;
                s_ui.cal_page = 0;
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        case UI_STATS_HIT_CAL_MODE: {
            bool want_month = hit.value != 0;
            if (s_ui.cal_show_month_books != want_month) {
                s_ui.cal_show_month_books = want_month;
                s_ui.cal_page = 0;
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        }
        case UI_STATS_HIT_PAGE_PREV:
            return move_page(-1);
        case UI_STATS_HIT_PAGE_NEXT:
            return move_page(1);
        case UI_STATS_HIT_OPEN_BOOK_DETAIL:
            if (app_reading_journal_load_book_detail(hit.book_id)) {
                const reading_stats_book_detail_t *loaded = app_reading_journal_book_detail();
                s_ui.book_detail_open = true;
                uint32_t ym = today_ym(today);
                if (loaded->day_count > 0) ym = loaded->days[loaded->day_count - 1u].month;
                pick_detail_day_for_month(loaded, ym);
            } else {
                s_ui.book_detail_open = false;
            }
            return APP_REDRAW_PAGE;
        case UI_STATS_HIT_CHART_STYLE:
            if (s_ui.chart_style != (reading_stats_style_t)hit.value) {
                s_ui.chart_style = (reading_stats_style_t)hit.value;
                if (s_ui.chart_style == READING_STATS_STYLE_HEATMAP && s_ui.chart_range > READING_STATS_RANGE_30D)
                    s_ui.chart_range = READING_STATS_RANGE_14D;
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        case UI_STATS_HIT_CHART_METRIC:
            if (s_ui.chart_metric != (reading_stats_metric_t)hit.value) {
                s_ui.chart_metric = (reading_stats_metric_t)hit.value;
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        case UI_STATS_HIT_CHART_RANGE:
            if (s_ui.chart_range != (reading_stats_range_t)hit.value) {
                s_ui.chart_range = (reading_stats_range_t)hit.value;
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        case UI_STATS_HIT_BOOK_SORT:
            if (s_ui.book_sort != (reading_stats_book_sort_t)hit.value) {
                s_ui.book_sort = (reading_stats_book_sort_t)hit.value;
                s_ui.book_page = 0;
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        case UI_STATS_HIT_DETAIL_MONTH_PREV:
            return step_detail_month(-1);
        case UI_STATS_HIT_DETAIL_MONTH_NEXT:
            return step_detail_month(1);
        case UI_STATS_HIT_DETAIL_DAY:
            if (hit.value && hit.value != s_ui.detail_day) {
                s_ui.detail_day = hit.value;
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        case UI_STATS_HIT_OPEN_READER: {
            const char *path = app_reading_journal_open_book_path();
            if (!path) return APP_REDRAW_PAGE;
            if (app_book_request_open_from_home(path)) ui_nav_request(ctx, 1);
            return APP_REDRAW_NONE;
        }
        default:
            return APP_REDRAW_NONE;
    }
}

static app_redraw_t tick(app_ctx_t *ctx) {
    if (ctx->consumed || (ctx->touch && ctx->touch->touched)) return APP_REDRAW_NONE;
    if (!app_reading_journal_poll()) return APP_REDRAW_NONE;
    const reading_journal_date_t *today = app_reading_journal_today();
    uint32_t t_ym = today_ym(today);
    if (!app_reading_journal_card_ready()) {
        s_ui.book_detail_open = false;
        return APP_REDRAW_PAGE;
    }
    if (today && s_opened_day != today->serial) {
        if (!today->serial || !s_opened_day ||
            (s_ui.cal_month == s_opened_month && s_ui.cal_selected_day == s_opened_today) ||
            (s_ui.cal_month > t_ym)) {
            s_ui.cal_month = t_ym;
            s_ui.cal_selected_day = (unsigned)today->day;
            s_ui.cal_page = 0;
            if (t_ym) app_reading_journal_select_month(t_ym);
        }
        s_opened_day = today->serial;
        s_opened_today = (unsigned)today->day;
        s_opened_month = t_ym;
    }
    return APP_REDRAW_PAGE;
}

static void flush(app_ctx_t *ctx) {
    (void)ctx;
    (void)app_reading_journal_flush();
}

static void media_lost(app_ctx_t *ctx) {
    (void)ctx;
    s_ui.book_detail_open = false;
}

static void media_ready(app_ctx_t *ctx) {
    (void)ctx;
    (void)app_reading_journal_poll();
    if (!s_ui.cal_month) s_ui.cal_month = today_ym(app_reading_journal_today());
    if (s_ui.cal_month) app_reading_journal_select_month(s_ui.cal_month);
}

static app_redraw_t key(app_ctx_t *ctx, int value) {
    if (value == UI_KEY_2) {
        ui_nav_request(ctx, 0);
        return APP_REDRAW_NONE;
    }
    if (s_ui.book_detail_open) {
        s_ui.book_detail_open = false;
        return APP_REDRAW_PAGE;
    }
    ctx->request_return = true;
    return APP_REDRAW_NONE;
}

static app_redraw_t held_key(app_ctx_t *ctx, int value) {
    (void)ctx;
    return value == UI_KEY_2 ? APP_REDRAW_FULL : APP_REDRAW_NONE;
}

static bool no_handle(app_ctx_t *ctx) {
    (void)ctx;
    return false;
}

static app_back_result_t edge_back(app_ctx_t *ctx) {
    if (s_ui.book_detail_open) {
        s_ui.book_detail_open = false;
        return (app_back_result_t){APP_REDRAW_PAGE, true};
    }
    ctx->request_return = true;
    return (app_back_result_t){APP_REDRAW_NONE, true};
}

const app_desc_t app_reading_journal = {
    .edge_back = edge_back,
    .title = "阅读统计",
    .detail = "阅读统计与历史记录",
    .enter_full = false,
    .owns_keys = true,
    .defer_middle_short = true,
    .on_key = key,
    .on_key_long = held_key,
    .menu_handle_enabled = no_handle,
    .on_enter = enter,
    .on_exit = flush,
    .on_before_lock = flush,
    .on_media_lost = media_lost,
    .on_media_ready = media_ready,
    .render = render,
    .on_gesture = gesture,
    .on_tick = tick,
};
