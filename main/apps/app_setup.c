/* 四步引导须安装推荐字体，系统与阅读共用。/ Setup requires the recommended font for both UI and reading. */
#include "app_setup.h"
#include <stdio.h>
#include <string.h>
#include "app_font_context.h"
#include "app_registry.h"
#include "app_transfer_mode.h"
#include "assets/setup_font_samples.h"
#include "display_geometry.h"
#include "font_download.h"
#include "home_components.h"
#include "settings.h"
#include "ttf_font.h"
#include "ttf_font_preview.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_locale.h"
#include "ui_packed_art.h"
#include "weather_service.h"
#include "wifi_transfer.h"

static app_setup_mode_t mode;
static ui_language_t preview;
static setup_step_t step;
static app_home_preset_t selected_preset;
static const char* notice;
static bool pending, returning_from_wifi;
static bool wifi_ready;
static char wifi_ssid[33];
static int64_t wifi_polled_ms;
static const setup_step_t pages[] = { SETUP_LANGUAGE, SETUP_WIFI, SETUP_FONT, SETUP_HOME };
enum { PAGE_COUNT = sizeof(pages) / sizeof(pages[0]) };
static unsigned progress;
static bool installed, load_slots;
static int64_t last_meter_ms;
static const bool full_modes[] = { true, true, false, false };
static const char* const preset_names[APP_HOME_PRESET_COUNT] = {
    "全能四件套", "错落四件套", "双栏四件套", "经典双大卡"
};
static const char* const preset_descs[APP_HOME_PRESET_COUNT] = {
    "2×2 阅读 + 2×1 天气 + 1×1 统计与书库",
    "2×2 阅读 + 1×2 天气 + 1×1 统计与书库",
    "1×2 阅读与书库 + 2×1 天气与统计",
    "2×2 最近阅读 + 2×2 天气预报"
};
const app_desc_t* app_setup_start(app_setup_mode_t requested) {
    mode = requested;
    preview = ui_language();
    notice = NULL;
    pending = returning_from_wifi = installed = false;
    load_slots = true;
    step = mode == APP_SETUP_RESUME      ? app_setup_step()
           : mode == APP_SETUP_FONT_ONLY ? SETUP_FONT
                                         : SETUP_LANGUAGE;
    return app_setup_page();
}
static void start_download(app_ctx_t* ctx) {
    pending = font_download_start();
    progress = 0;
    last_meter_ms = ctx->now_ms;
    notice = pending ? NULL : "下载失败，请重试";
}
static bool advance(setup_step_t next);
static bool read_wifi(void) {
    wifi_transfer_status_t status;
    wifi_transfer_get_status(&status);
    bool ready = status.mode == WIFI_TRANSFER_MODE_STA && status.network_ready;
    const char* ssid = ready ? status.wifi_ssid : "";
    bool changed = wifi_ready != ready || strcmp(wifi_ssid, ssid) != 0;
    wifi_ready = ready;
    snprintf(wifi_ssid, sizeof(wifi_ssid), "%s", ssid);
    return changed;
}
static bool recommended_font_selected(void) {
    const char* path = font_download_path();
    return !strcmp(app_settings_system_font_path(), path) && !strcmp(app_settings_font_path(), path);
}
static void enter(app_ctx_t* ctx) {
    if (load_slots) {
        load_slots = false;
        // 旧版可跳过字体后停在首页设置，恢复时须检查两项选择和实际加载结果。
        // Older wizards could skip installation. Check both choices and the live face on resume.
        if (step == SETUP_HOME) {
            installed = recommended_font_selected() && ttf_font_ready() &&
                        !strcmp(ttf_font_path(), font_download_path());
            if (!installed) step = SETUP_FONT;
        }
        app_weather_init();
        app_home_components_init(app_weather_view()->enabled);
        selected_preset = APP_HOME_PRESET_ALL_IN_ONE;
        const app_home_grid_t* cur = app_home_grid_get();
        for (unsigned p = 0; p < APP_HOME_PRESET_COUNT; ++p) {
            app_home_grid_t candidate;
            app_home_grid_preset((app_home_preset_t)p, &candidate);
            if (cur->count == candidate.count &&
                memcmp(cur->items, candidate.items, cur->count * sizeof(cur->items[0])) == 0) {
                selected_preset = (app_home_preset_t)p;
                break;
            }
        }
    }
    if (step == SETUP_WIFI || returning_from_wifi) {
        read_wifi();
        wifi_polled_ms = ctx->now_ms;
        if (returning_from_wifi && app_transfer_take_setup_wifi_success() && wifi_ready) {
            if (step == SETUP_WIFI) advance(SETUP_FONT);
            else if (step == SETUP_FONT) start_download(ctx);
        }
        returning_from_wifi = false;
    }
}
static bool modal(app_ctx_t* ctx) {
    (void)ctx;
    return true;
}
static bool no_menu(app_ctx_t* ctx) {
    (void)ctx;
    return false;
}
static void stop(app_ctx_t* ctx) {
    (void)ctx;
    if (pending) {
        font_download_quiesce(3500);
        pending = false;
        notice = "下载已取消";
    }
}
/* ---- 纸页与控件 / Page and controls ---- */
enum { LEFT = 40, WIDTH = 604, SAMPLE_TOP = 526, FOOT_Y = 1036, ROW_Y = 448, ROW_H = 94 };
static const EpdRect back_rect = { LEFT, 40, 160, 70 };
static const EpdRect meter = { LEFT, 790, WIDTH, 64 };
static EpdRect dirty;

static bool has_back(void) {
    return step != SETUP_LANGUAGE || mode != APP_SETUP_RESUME;
}
static EpdRect language_row(int i) {
    return (EpdRect){ LEFT, 356 + i * 143, WIDTH, 143 };
}
static EpdRect preset_row(unsigned i) {
    return (EpdRect){ LEFT, 356 + (int)i * 138, WIDTH, 122 };
}
static EpdRect action_rect(bool primary) {
    bool split = step == SETUP_WIFI && !wifi_ready;
    return (EpdRect){ split && primary ? 312 : LEFT, FOOT_Y, split ? (primary ? 332 : 252) : WIDTH,
                      92 };
}
static void text_box(
    uint8_t* fb, EpdRect r, int px, const char* s, enum EpdFontFlags align, bool inv) {
    // 预览不修改系统语言；栈上副本不会被普通绘制路径二次翻译。/ Preview independently; stack text bypasses a second translation in the shared renderer.
    char shown[160];
    snprintf(shown, sizeof(shown), "%s", ui_tr_for(preview, s));
    ui_setup_text_box(fb, r, px, shown, align, inv);
}
static void left(uint8_t* fb, EpdRect r, int px, const char* s) {
    text_box(fb, r, px, s, EPD_DRAW_ALIGN_LEFT, false);
}
static void rule(uint8_t* fb, int y) {
    ui_fill_rect_fast((EpdRect){ LEFT, y, WIDTH, 2 }, 0x90, fb);
}
static void radio_mark(uint8_t* fb, int x, int y, bool on) {
    epd_fill_circle(x, y, 13, 0, fb);
    epd_fill_circle(x, y, 11, 255, fb);
    if (on) epd_fill_circle(x, y, 7, 0, fb);
}
static int page_index(void) {
    for (int i = 0; i < PAGE_COUNT; ++i) if (pages[i] == step) return i;
    return 0;
}
static void draw_header(uint8_t* fb) {
    if (has_back()) {
        ui_draw_icon(fb, 54, 75, 26, UI_ICON_CHEVRON_LEFT, 0);
        left(fb, (EpdRect){ 78, 40, 120, 70 }, 26, "返回");
    } else {
        left(fb, back_rect, 34, "mogo");
    }
    if (full_modes[mode]) {
        int index = page_index();
        char count[16];
        snprintf(count, sizeof(count), "%02d / %02d", index + 1, PAGE_COUNT);
        text_box(fb, (EpdRect){ 456, 40, 188, 70 }, 26, count, EPD_DRAW_ALIGN_RIGHT, false);
        enum { GAP = 8, SEGMENT = (WIDTH - (PAGE_COUNT - 1) * GAP) / PAGE_COUNT };
        for (int i = 0; i < PAGE_COUNT; ++i)
            ui_fill_rect_fast(
                (EpdRect){ LEFT + (SEGMENT + GAP) * i, 132, SEGMENT, i <= index ? 6 : 2 },
                i <= index ? 0 : 0x90, fb);
    } else
        rule(fb, 132);
    left(
        fb, (EpdRect){ LEFT, 182, WIDTH, 84 }, 60,
        step == SETUP_LANGUAGE ? "系统语言"
        : step == SETUP_WIFI   ? "Wi-Fi"
        : step == SETUP_FONT   ? "系统字体"
                               : "首页组件");
    left(
        fb, (EpdRect){ LEFT, 275, WIDTH, 52 }, 27,
        step == SETUP_LANGUAGE  ? "选择你想使用的语言。"
        : step == SETUP_WIFI    ? "连接 Wi-Fi 下载推荐字体。"
        : step == SETUP_HOME    ? "为首页的上下两区各选一项。"
                                : "安装后自动设为系统字体和阅读字体。");
}
static void draw_languages(uint8_t* fb) {
    for (int i = 0; i < UI_LANG_COUNT; ++i) {
        EpdRect r = language_row(i);
        rule(fb, r.y);
        left(
            fb, (EpdRect){ r.x + 4, r.y + 10, WIDTH - 84, r.height - 20 }, 43, ui_language_name(i));
        radio_mark(fb, 616, r.y + r.height / 2, i == (int)preview);
    }
    rule(fb, language_row(UI_LANG_COUNT).y);
}
static void draw_wifi(uint8_t* fb) {
    rule(fb, 370);
    ui_draw_icon(fb, LEFT + 23, 445, 44, UI_ICON_WIFI, 0);
    left(fb, (EpdRect){ LEFT + 68, 413, WIDTH - 68, 64 }, 28, "2.4 GHz Wi-Fi");
    left(fb, (EpdRect){ LEFT, 505, WIDTH, 90 }, 52, wifi_ready ? "已连接" : "尚未连接");
    EpdRect detail = { LEFT, 606, WIDTH, 64 };
    if (wifi_ready && wifi_ssid[0])
        ui_setup_text_box(fb, detail, 30, wifi_ssid, EPD_DRAW_ALIGN_LEFT, false);
    else
        left(fb, detail, 28, wifi_ready ? "可以继续设置系统字体。" : "TF 卡已有推荐字体时可直接使用。");
    rule(fb, 708);
}
static bool paint_specimen(const uint8_t *sample, size_t bytes, void *ctx) {
    uint8_t *fb = ctx;
    const uint8_t *end = sample + bytes;
    enum { PAIRS = SETUP_SAMPLE_WIDTH / 2, TOTAL = PAIRS * SETUP_SAMPLE_HEIGHT };
    _Static_assert(SETUP_SAMPLE_WIDTH <= WIDTH && SETUP_SAMPLE_WIDTH % 2 == 0, "Specimen width");
    _Static_assert(UI_LANG_CN == 0 && UI_LANG_TW == 1 && UI_LANG_EN == 2 && UI_LANG_COUNT == 3, "Specimen order");
    for (int pos = 0; pos < TOTAL;) {
        if (sample == end) return false;
        uint8_t token = *sample++;
        int count = (token & 127) + 1;
        if (count > TOTAL - pos) return false;
        if (!(token & 128)) {
            pos += count;
            continue;
        }
        if (count > end - sample) return false;
        while (count--) {
            uint8_t pair = *sample++;
            int x = LEFT + 2 * (pos % PAIRS), y = SAMPLE_TOP + pos / PAIRS;
            if (pair >> 4) epd_draw_pixel(x, y, 255 - 17 * (pair >> 4), fb);
            if (pair & 15) epd_draw_pixel(x + 1, y, 255 - 17 * (pair & 15), fb);
            ++pos;
        }
    }
    return sample == end;
}
static void draw_font(uint8_t* fb) {
    char meta[64];
    rule(fb, 346);
    left(fb, (EpdRect){ LEFT, 358, WIDTH, 45 }, 25, "推荐字体");
    left(fb, (EpdRect){ LEFT, 403, WIDTH, 66 }, 52, "霞鹜新晰黑");
    snprintf(
        meta, sizeof(meta), "Screen   /   %.1f MiB",
        font_download_bytes() / 1048576.0);
    left(fb, (EpdRect){ LEFT, 469, WIDTH, 45 }, 28, meta);
    if (!ui_packed_art_paint(UI_ART_SETUP, preview, paint_specimen, fb))
        ui_clear_rect_fast(fb, (EpdRect){LEFT, SAMPLE_TOP, SETUP_SAMPLE_WIDTH, SETUP_SAMPLE_HEIGHT});
    rule(fb, 708);
    ui_draw_icon(fb, 56, 752, 30, UI_ICON_WIFI, 0);
    left(fb, (EpdRect){ 88, 718, WIDTH - 48, 68 }, 25, "通过 Wi-Fi 下载到 TF 卡");
}
static void draw_meter(uint8_t* fb) {
    char pct[12];
    snprintf(pct, sizeof(pct), "%u%%", progress);
    ui_clear_rect_fast(fb, meter);
    // 黑白轨道避免 DU 无法还原浅灰填充。/ A binary track avoids gray fills that DU cannot reproduce.
    ui_fill_rect_fast((EpdRect){ LEFT, meter.y + 31, 488, 2 }, 0, fb);
    int filled = (int)(488 * progress / 100);
    if (filled) ui_fill_rect_fast((EpdRect){ LEFT, meter.y + 26, filled, 12 }, 0, fb);
    text_box(
        fb, (EpdRect){ 540, meter.y, 104, meter.height }, 30, pct, EPD_DRAW_ALIGN_RIGHT, false);
}
static void draw_preset_wireframe(uint8_t* fb, EpdRect box, app_home_preset_t preset) {
    ui_fill_round_rect_raw(fb, box, 10, 0xF0);
    ui_draw_round_rect_raw(fb, box, 10, 0x80);
    app_home_grid_t g;
    app_home_grid_preset(preset, &g);
    const int pad = 6, gap = 3;
    int cw = (box.width - pad * 2 - gap) / 2;
    int ch = (box.height - pad * 2 - gap * 3) / 4;
    for (unsigned i = 0; i < g.count; ++i) {
        const app_home_grid_item_t* it = &g.items[i];
        EpdRect cell = {
            box.x + pad + (int)it->col * (cw + gap),
            box.y + pad + (int)it->row * (ch + gap),
            (int)it->w * cw + ((int)it->w - 1) * gap,
            (int)it->h * ch + ((int)it->h - 1) * gap,
        };
        ui_fill_round_rect_raw(fb, cell, 4, it->widget == APP_HOME_WIDGET_READING ? 0x30 : 0xFF);
        ui_draw_round_rect_raw(fb, cell, 4, 0x30);
    }
}
static void draw_layout(uint8_t* fb) {
    for (unsigned p = 0; p < APP_HOME_PRESET_COUNT; ++p) {
        EpdRect r = preset_row(p);
        bool on = selected_preset == (app_home_preset_t)p;
        ui_draw_round_rect_raw(fb, r, 16, on ? 0 : 0x90);
        if (on) ui_draw_round_rect_raw(fb, ui_inset_rect(r, 1), 15, 0);
        draw_preset_wireframe(fb, (EpdRect){ r.x + 16, r.y + 15, 62, 92 }, (app_home_preset_t)p);
        left(fb, (EpdRect){ r.x + 96, r.y + 16, r.width - 156, 44 }, 28, preset_names[p]);
        left(fb, (EpdRect){ r.x + 96, r.y + 62, r.width - 156, 44 }, 21, preset_descs[p]);
        radio_mark(fb, r.x + r.width - 34, r.y + r.height / 2, on);
    }
    text_box(fb, (EpdRect){ LEFT, 916, WIDTH, 48 }, 22, "进入首页后，长按组件区可随时自由拼接",
             EPD_DRAW_ALIGN_CENTER, false);
}
static void action(uint8_t* fb, bool primary, const char* s) {
    EpdRect r = action_rect(primary);
    if (primary)
        ui_fill_round_rect(fb, r, 8, 0);
    else
        ui_draw_control_frame(fb, r, 8, 0);
    text_box(
        fb, (EpdRect){ r.x + 14, r.y + 6, r.width - 28, r.height - 12 }, 30, s,
        EPD_DRAW_ALIGN_CENTER, primary);
}
static void draw_footer(uint8_t* fb) {
    if (notice) left(fb, (EpdRect){ LEFT, 936, WIDTH, 76 }, 27, notice);
    if (step == SETUP_WIFI && !wifi_ready) {
        action(fb, false, "卡上已有");
        action(fb, true, "选择网络");
    } else if (step != SETUP_FONT || installed) {
        action(
            fb, true,
            step == SETUP_HOME || mode == APP_SETUP_FONT_ONLY ? "完成"
            : mode == APP_SETUP_LANGUAGE_ONLY                 ? "保存"
                                                              : "下一步");
    } else {
        action(fb, true, pending ? "取消下载" : "下载并使用");
    }
}
static void render(app_ctx_t* ctx, uint8_t* fb) {
    (void)ctx;
    ui_clear_page(fb);
    draw_header(fb);
    if (step == SETUP_LANGUAGE)
        draw_languages(fb);
    else if (step == SETUP_WIFI)
        draw_wifi(fb);
    else if (step == SETUP_HOME)
        draw_layout(fb);
    else {
        draw_font(fb);
        if (pending) draw_meter(fb);
    }
    draw_footer(fb);
}
static display_rect_t area_hint(app_ctx_t* ctx) {
    (void)ctx;
    return display_rect_from_epd(dirty);
}
static bool advance(setup_step_t next) {
    if (!app_setup_save(preview, full_modes[mode] ? next : app_setup_step())) {
        notice = "保存失败，请重试";
        return false;
    }
    step = next;
    if (step == SETUP_WIFI) read_wifi();
    notice = NULL;
    return true;
}
static app_back_result_t setup_back(app_ctx_t *ctx) {
    if (!has_back()) return (app_back_result_t){APP_REDRAW_NONE, false};
    stop(ctx);
    if (!full_modes[mode] || step == SETUP_LANGUAGE) {
        if (mode == APP_SETUP_REPLAY && app_setup_step() != SETUP_DONE &&
            !app_setup_save(ui_language(), SETUP_DONE)) {
            notice = "保存失败，请重试";
            return (app_back_result_t){APP_REDRAW_PAGE, false};
        }
        ctx->request_app = app_at(3);
        return (app_back_result_t){APP_REDRAW_NONE, true};
    }
    int index = page_index();
    bool accepted = index > 0 && advance(pages[index - 1]);
    return (app_back_result_t){APP_REDRAW_PAGE, accepted};
}
static app_redraw_t tap(app_ctx_t* ctx, const ui_gesture_event_t* ev) {
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    int x = ev->x0, y = ev->y0;
    if (ui_rect_hit(back_rect, x, y)) return setup_back(ctx).redraw;
    if (step == SETUP_LANGUAGE) {
        for (int i = 0; i < UI_LANG_COUNT; ++i) {
            if (!ui_rect_hit(language_row(i), x, y) || (int)preview == i) continue;
            preview = i;
            installed = false;
            notice = NULL;
            return APP_REDRAW_PAGE;
        }
    }
    if (step == SETUP_WIFI) {
        if (!wifi_ready && ui_rect_hit(action_rect(true), x, y)) {
            notice = NULL;
            returning_from_wifi = true;
            app_transfer_open_setup_wifi(ctx);
            return APP_REDRAW_NONE;
        }
        if (!ui_rect_hit(action_rect(wifi_ready), x, y)) return APP_REDRAW_NONE;
        advance(SETUP_FONT);
        return APP_REDRAW_PAGE;
    }
    if (step == SETUP_FONT && !installed) {
        if (!ui_rect_hit(action_rect(true), x, y)) return APP_REDRAW_NONE;
        if (pending)
            stop(ctx);
        else
            start_download(ctx);
        return APP_REDRAW_PAGE;
    }
    if (step == SETUP_HOME) {
        for (unsigned p = 0; p < APP_HOME_PRESET_COUNT; ++p) {
            if (!ui_rect_hit(preset_row(p), x, y) || selected_preset == (app_home_preset_t)p) continue;
            selected_preset = (app_home_preset_t)p;
            notice = NULL;
            return APP_REDRAW_PAGE;
        }
    }
    if (!ui_rect_hit(action_rect(true), x, y)) return APP_REDRAW_NONE;
    if (step == SETUP_LANGUAGE) {
        bool language_only = mode == APP_SETUP_LANGUAGE_ONLY;
        if (advance(language_only ? SETUP_LANGUAGE : SETUP_WIFI) && language_only)
            ctx->request_app = app_at(3);
    } else if (step == SETUP_FONT) {
        if (mode == APP_SETUP_FONT_ONLY)
            ctx->request_app = app_at(3);
        else
            advance(SETUP_HOME);
    } else if (!app_home_grid_apply_preset(selected_preset))
        notice = "保存失败，请重试";
    else if (advance(SETUP_DONE))
        ctx->request_app = app_home_page();
    return ctx->request_app ? APP_REDRAW_NONE : APP_REDRAW_PAGE;
}
static bool save_recommended_font(const char* path) {
    char previous[TTF_FONT_PATH_MAX];
    snprintf(previous, sizeof(previous), "%s", app_settings_system_font_path());
    bool change_system = strcmp(previous, path) != 0;
    if (change_system) {
        app_settings_set_system_font_path(path);
        if (strcmp(app_settings_system_font_path(), path)) return false;
    }
    if (strcmp(app_settings_font_path(), path)) app_settings_set_font_path(path);
    if (recommended_font_selected()) return true;
    // 阅读字体保存失败时尝试恢复原系统字体，仍留在本步重试。
    // Try to restore the previous UI face if saving the reading face fails. Keep setup here for retry.
    if (change_system) app_settings_set_system_font_path(previous);
    return false;
}
static app_redraw_t tick(app_ctx_t* ctx) {
    if (step == SETUP_WIFI && ctx->now_ms - wifi_polled_ms >= 1000) {
        wifi_polled_ms = ctx->now_ms;
        return read_wifi() ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
    }
    if (!pending) return APP_REDRAW_NONE;
    font_job_state_t s = font_download_state();
    if (s == FONT_BUSY) {
        unsigned p = font_download_percent() / 5 * 5;
        if (p > 100) p = 100;
        if (p <= progress || ctx->now_ms - last_meter_ms < 500) return APP_REDRAW_NONE;
        last_meter_ms = ctx->now_ms;
        progress = p;
        draw_meter(ctx->fb);
        dirty = meter;
        return APP_REDRAW_AREA;
    }
    pending = false;
    if (s == FONT_NEEDS_WIFI) {
        returning_from_wifi = true;
        app_transfer_open_setup_wifi(ctx);
        return APP_REDRAW_NONE;
    }
    if (s == FONT_READY) {
        const char* path = font_download_path();
        (void)ttf_font_preview_cache_clear();
        bool loaded = ttf_font_open_stream(path) == ESP_OK && ttf_font_ready() &&
                      !strcmp(ttf_font_path(), path);
        installed = loaded && save_recommended_font(path);
        app_font_activate_system();
        notice = !loaded ? "字体无法加载" : installed ? "字体已安装" : "保存失败，请重试";
    } else
        notice = s == FONT_CONFLICT    ? "请移走卡上同名字体后重试"
                 : s == FONT_NO_CARD   ? "请插入 TF 卡"
                 : s == FONT_NO_SPACE  ? "TF 卡空间不足"
                 : s == FONT_CANCELLED ? "下载已取消"
                                       : "下载失败，请重试";
    return APP_REDRAW_PAGE;
}
static void media_lost(app_ctx_t* ctx) {
    installed = false;
    stop(ctx);
    if (step == SETUP_HOME) step = SETUP_FONT;
    if (step == SETUP_FONT) notice = "请插入 TF 卡";
}
const app_desc_t app_setup = { .title = "开机引导",
                               .owns_keys = true,
                               .enter_full = true,
                               .menu_handle_enabled = no_menu,
                               .modal_input_owned = modal,
                               .on_enter = enter,
                               .on_exit = stop,
                               .on_before_lock = stop,
                               .on_media_lost = media_lost,
                               .area_hint = area_hint,
                               .render = render,
                               .edge_back = setup_back, .on_gesture = tap,
                               .on_tick = tick };
