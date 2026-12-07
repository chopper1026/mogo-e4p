/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：从主循环提取导航动作，保持页面回调、系统字体、返回恢复与呈现顺序。
 * English: Navigation extracted from the loop, retaining page callbacks, system fonts, return restoration and presentation ordering.
 *
 * 冻结（用户2026-12-07修订）：彻底禁用旧版「功能」调试启动菜单（ui_menu），任何返回、菜单请求或把手均不得打开该页；
 * 无来源页返回时统一回到首页（已在首页则原地保持）。
 * Frozen (user revision 2026-12-07): permanently disable the legacy launcher menu (ui_menu); no return, menu request or handle may open it.
 * Returning without a recorded origin falls back to Home (or stays on Home if already there).
 */
#include "app_navigation.h"
#include "app_registry.h"
#include "app_content_open.h"
#include "ttf_font.h"
#include "app_font_context.h"
#include "display.h"
#include "time_service.h"
#include "ota_auto.h"
#include "ui_kit.h"
#include "ui_menu.h"
#include "ui_nav.h"
#include "esp_log.h"

#define TAG "app_loop"
extern const app_desc_t app_transfer;
extern const app_desc_t app_book;

// 快捷栏从正文离开时保留原有一次性返回快照，其他导航不扩大其有效期。
// Retain the existing one-shot quick-layer reader snapshot without extending its lifetime through other navigation.
static bool s_quick_return_body;
static char s_quick_return_path[256];
static bool s_nav_contact_down, s_nav_polled;

bool app_navigation_main_page_ready(app_ctx_t* ctx, const app_desc_t* app) {
    int index = app_index_of(app);
    return index >= 0 && index < 4 &&
           app->main_page_visible && app->main_page_visible(ctx);
}

app_redraw_t app_navigation_main_key_action(app_ctx_t *ctx,const app_desc_t *current,int key,bool held) {
    if (held) {
        if (key != UI_KEY_2) return APP_REDRAW_NONE;
        return current->on_manual_refresh ? current->on_manual_refresh(ctx) : APP_REDRAW_FULL;
    }
    app_redraw_t redraw=APP_REDRAW_NONE;
    if(current->on_main_key && current->on_main_key(ctx,key,&redraw))return redraw;
    int tab=app_index_of(current);
    if(tab>=0 && tab<4 && (key==UI_KEY_1||key==UI_KEY_3))
        ui_nav_request(ctx,(tab+(key==UI_KEY_1?3:1))%4);
    return APP_REDRAW_NONE;
}

static void app_navigation_switch_to(
    app_ctx_t* ctx, const app_desc_t** current, const app_desc_t* next
) {
    if (next == NULL || next == *current) return;
    pico_ota_auto_request_cancel();
    bool main_source = app_navigation_main_page_ready(ctx, *current);
    bool reader_source = *current == &app_book && !main_source;
    bool shelf_source = main_source && app_index_of(*current) == 1;
    display_main_transition_cancel();
    if ((*current)->on_exit != NULL) (*current)->on_exit(ctx);
    // 传书页独占无线：进页前取消在途的后台对时，页面的会话才起得来。
    // The transfer page owns the radio: an in-flight background sync cancels before entry, or the
    // page's own session cannot start.
    if (next == &app_transfer) app_time_service_cancel();
    *current = next;
    app_font_activate_system();
    if (next->on_enter != NULL) next->on_enter(ctx);
    if (main_source && app_navigation_main_page_ready(ctx, next)) display_main_transition_arm(next, shelf_source, true);
    const bool reader_return = reader_source && app_navigation_main_page_ready(ctx, next);
    if (reader_return) display_request_full_refresh();
    app_present(ctx, next, reader_return || next->enter_full ? APP_REDRAW_FULL : APP_REDRAW_PAGE);
    display_main_transition_disarm();
    ESP_LOGI(TAG, "page -> %s", next->title);
}

void app_navigation_capture_reader_return(const app_desc_t *current) {
    // 阅读弹层仍属于当前书；由阅读会话检查排除书架、无书和保存失败的状态。
    // Reader sheets still belong to the active book; the session excludes shelf, missing-book and failed-save states.
    s_quick_return_body = current == &app_book &&
        app_book_resume_context(s_quick_return_path, sizeof(s_quick_return_path));
}

bool app_poll_main_navigation_from(app_ctx_t *ctx,unsigned current_tab) {
    if(!ctx||!ctx->read_touch)return false;
    if(ctx->request_app)return true;
    app_touch_t touch={0};
    if(ctx->read_touch(ctx->touch_context,&touch)!=ESP_OK||!touch.touched||touch.count!=1) {
        s_nav_contact_down=s_nav_polled=false;return false;
    }
    int index=ui_nav_hit(touch.x,touch.y);
    if(index<0){s_nav_contact_down=true;return false;}
    if(!s_nav_contact_down) {
        s_nav_contact_down=s_nav_polled=true;
        if((unsigned)index!=current_tab)ui_nav_request(ctx,index);
        ctx->user_activity=true;
    }
    return ctx->request_app!=NULL;
}
bool app_poll_main_navigation(app_ctx_t *ctx) {return app_poll_main_navigation_from(ctx,1);}

void app_navigation_reset_contact(void) {
    s_nav_contact_down = s_nav_polled = false;
}

void app_navigation_observe_contact(esp_err_t error, bool touched) {
    if (error != ESP_OK || !touched) app_navigation_reset_contact();
}

bool app_navigation_contact_polled(void) { return s_nav_polled; }

void app_navigation_claim_contact(void) { s_nav_contact_down = true; }
void app_navigation_claim_bar(void) { s_nav_contact_down = s_nav_polled = true; }

void app_navigation_apply_request(app_ctx_t *ctx, const app_desc_t **current,
                                   bool *menu_open, int *menu_leaf,
                                   app_navigation_history_t *history,
                                   app_navigation_request_t request,
                                   app_navigation_menu_present_t present_menu,
                                   void *menu_context) {
    (void)menu_leaf;
    (void)present_menu;
    (void)menu_context;
    const app_desc_t *next = request.next;
    *menu_open = false;
    if (request.go_back) {
        bool main_source = app_navigation_main_page_ready(ctx, *current);
        bool reader_source = *current == &app_book && !main_source;
        bool shelf_source = main_source && app_index_of(*current) == 1;
        display_main_transition_cancel();
        const app_desc_t *origin = history->return_app;
        const app_desc_t *home = app_home_page();
        const app_desc_t *target = origin ? origin : (*current != home ? home : NULL);
        history->return_app = NULL;
        history->return_to_menu = false;
        if (target && target != *current) {
            if ((*current)->on_exit) (*current)->on_exit(ctx);
            *current = target;
            app_font_activate_system();
            // 快捷栏长按离开阅读正文后的返回：按离开时的书重开正文，沿用当前显隐设置。
            // Returning from a quick-bar hold that left the reading body reopens
            // that book with current bar settings instead of landing on the shelf.
            if (origin && *current == &app_book && s_quick_return_body)
                (void)app_book_request_return_to_body(s_quick_return_path);
            if ((*current)->on_enter) (*current)->on_enter(ctx);
            // 仅返回到真实来源页时恢复通用页码，避免覆盖兜底首页默认状态。
            // Restore the shared leaf only for a recorded origin, preserving Home defaults on fallback.
            if (origin) ctx->leaf = history->return_leaf;
            // 一次返回就用掉恢复点；没有来源页时也不留到下次。
            // One return consumes the resume point, even when there is no origin page.
            s_quick_return_body = false;
            if (main_source && app_navigation_main_page_ready(ctx, *current))
                display_main_transition_arm(*current, shelf_source, true);
            const bool reader_return = reader_source && app_navigation_main_page_ready(ctx, *current);
            if (reader_return) display_request_full_refresh();
            app_present(ctx, *current, reader_return ? APP_REDRAW_FULL : APP_REDRAW_PAGE);
            display_main_transition_disarm();
        } else {
            // 已在首页且无更早来源时原地保持，不再弹出旧版功能菜单。
            // Stay on Home when already there with no earlier origin; never open the legacy menu.
            s_quick_return_body = false;
        }
    } else if (next) {
        if (next != *current) {
            // 快捷栏从正文离开的那次切页保留恢复点；之后从别的页面再切页就作废。
            // Keep the resume point for the switch that left the reading body; a
            // later switch from another page invalidates it.
            if (*current != &app_book) s_quick_return_body = false;
            history->return_app = *current;
            history->return_leaf = ctx->leaf;
            history->return_to_menu = false;
            history->return_menu_leaf = 0;
        }
        app_navigation_switch_to(ctx, current, next);
    }
}
