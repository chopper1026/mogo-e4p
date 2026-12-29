/* 引导、配网返回和必装字体。/ Exercise setup, provisioning return and required font installation. */
#include <assert.h>
#include "../main/assets/setup_font_samples.h"
#include "app_setup.h"
#include "ui_packed_art.h"
#include "font_download.h"
#include "home_components.h"
#include "transfer_ui_test_env.h"
void (*test_observe_pixel)(int x, int y, uint8_t gray);
static ui_language_t saved;
static setup_step_t saved_step;
static app_home_preset_t actual_preset;
static app_home_grid_t actual_grid;
static int writes, downloads;
static font_job_state_t job;
static bool wifi_success, save_failed;
static const app_desc_t home, transfer, settings_page;
static const app_desc_t* setup_settings_page(int index) { assert(index == 3); return &settings_page; }
#define app_at setup_settings_page
extern const app_desc_t app_setup;
const app_desc_t* app_setup_page(void) {
    return &app_setup;
}
static const app_desc_t* app_home_page(void) {
    return &home;
}
ui_language_t ui_language(void) {
    return saved;
}
setup_step_t app_setup_step(void) {
    return saved_step;
}
bool app_setup_save(ui_language_t l, setup_step_t s) {
    if (save_failed) return false;
    saved = l;
    saved_step = s;
    return true;
}
const char* ui_language_name(ui_language_t l) {
    return ((const char*[]){ "简体中文", "繁體中文", "English" })[l];
}
#include "catalog.inc"
void app_home_components_init(bool b) {
    (void)b;
}
void app_home_grid_preset(app_home_preset_t p, app_home_grid_t* out) {
    memset(out, 0, sizeof(*out));
    out->count = (uint8_t)(p == APP_HOME_PRESET_CLASSIC ? 2 : 4);
    out->items[0] = (app_home_grid_item_t){ APP_HOME_WIDGET_READING, 0, 0, (uint8_t)(p == APP_HOME_PRESET_DUAL_COL ? 1 : 2), 2 };
    out->items[1] = (app_home_grid_item_t){ APP_HOME_WIDGET_WEATHER, 0, 2, (uint8_t)(p == APP_HOME_PRESET_STAGGERED ? 1 : 2), (uint8_t)(p == APP_HOME_PRESET_CLASSIC || p == APP_HOME_PRESET_STAGGERED ? 2 : 1) };
}
const app_home_grid_t* app_home_grid_get(void) {
    return &actual_grid;
}
bool app_home_grid_apply_preset(app_home_preset_t p) {
    actual_preset = p;
    app_home_grid_preset(p, &actual_grid);
    ++writes;
    return true;
}
static void app_weather_init(void) {}
static const struct {
    bool enabled;
} weather = { false };
#define app_weather_view() (&weather)
bool font_download_start(void) {
    ++downloads;
    return true;
}
bool font_download_quiesce(unsigned t) {
    (void)t;
    return true;
}
font_job_state_t font_download_state(void) {
    return job;
}
static unsigned received;
unsigned font_download_percent(void) {
    return received;
}
const char* font_download_path(void) {
    return "font";
}
uint32_t font_download_bytes(void) {
    return 0;
}
void app_transfer_open_setup_wifi(app_ctx_t* c) {
    wifi_success = false;
    c->request_app = &transfer;
}
bool app_transfer_take_setup_wifi_success(void) {
    bool result = wifi_success;
    wifi_success = false;
    return result;
}
#define TTF_FONT_PATH_MAX 160
static char system_face[TTF_FONT_PATH_MAX], reading_face[TTF_FONT_PATH_MAX];
static const char* live_face;
static bool fail_system, fail_reading, fallback;
static int ttf_font_open_stream(const char* p) {
    live_face = fallback ? "builtin" : p;
    return ESP_OK;
}
static size_t ttf_font_preview_cache_clear(void) {
    return 0;
}
static bool ttf_font_ready(void) { return live_face != NULL; }
static const char* ttf_font_path(void) { return live_face; }
static void app_settings_set_system_font_path(const char* p) {
    if (!fail_system) snprintf(system_face, sizeof(system_face), "%s", p);
}
static const char* app_settings_system_font_path(void) { return system_face; }
static void app_settings_set_font_path(const char* p) {
    if (!fail_reading) snprintf(reading_face, sizeof(reading_face), "%s", p);
}
static const char* app_settings_font_path(void) { return reading_face; }
static void app_font_activate_system(void) { live_face = system_face; }
static char heading[128], counter[24];
typedef EpdRect display_rect_t;
#define display_rect_from_epd(r) (r)
enum EpdFontFlags { test_align_left = EPD_DRAW_ALIGN_LEFT };
static int meter_paints;
static void ui_setup_text_box(
    uint8_t* fb, EpdRect r, int px, const char* text, enum EpdFontFlags align, bool inverted) {
    (void)align;
    (void)inverted;
    if (strchr(text, '%')) ++meter_paints;
    (void)fb;
    (void)px;
    if (r.x == 456 && r.y == 40) snprintf(counter, sizeof(counter), "%s", text);
    if (r.y == 182) snprintf(heading, sizeof(heading), "%s", text);
}
#define ui_draw_control_frame(...) ((void)0)
#define ui_draw_round_rect_raw(...) ((void)0)
#define ui_fill_round_rect_raw(...) ((void)0)
#define ui_inset_rect(r, d) (r)
#define epd_fill_circle(...) ((void)0)
#include "setup_page.inc"
static app_redraw_t hit(app_ctx_t* c, int x, int y) {
    return app_setup.on_gesture(
        c, &(ui_gesture_event_t){ .type = UI_GESTURE_TAP, .x0 = x, .y0 = y });
}
static void boot(app_ctx_t* c) {
    assert(app_setup_start(APP_SETUP_RESUME) == &app_setup);
    app_setup.on_enter(c);
}
uintptr_t _rodata_start = UINTPTR_MAX, _rodata_end;
static const struct {const char *key, *tw, *en;} reference_catalog[] = {
#include "locale_catalog.inc"
};
int main(void) {
    assert(sizeof(catalog) / sizeof(*catalog) == sizeof(reference_catalog) / sizeof(*reference_catalog));
    for (size_t i = 0; i < sizeof(catalog) / sizeof(catalog[0]); ++i) {
        const char* items[] = { catalog[i].key, catalog_text(i, UI_LANG_TW), catalog_text(i, UI_LANG_EN) };
        for (unsigned j = 0; j < 3; ++j) {
            uintptr_t a = (uintptr_t)items[j], b = a + strlen(items[j]) + 1;
            if (a < _rodata_start) _rodata_start = a;
            if (b > _rodata_end) _rodata_end = b;
        }
    }
    for (size_t i = 0; i < sizeof(catalog) / sizeof(catalog[0]); ++i) {
        const char *key = catalog[i].key;
        assert(!strcmp(key, reference_catalog[i].key));
        assert(ui_tr_for(UI_LANG_CN, key) == key);
        const char *tw = ui_tr_for(UI_LANG_TW, key);
        assert(!strcmp(ui_tr_for(UI_LANG_EN, key), reference_catalog[i].en));
        assert(!strcmp(tw, reference_catalog[i].tw));
    }
    char signature[] = "系统语言";
    assert(ui_tr_for(UI_LANG_EN, signature) == signature);
    for (int l = 0; l < UI_LANG_COUNT; l++) {
        app_ctx_t c = { 0 };
        app_settings_set_system_font_path("original");
        app_settings_set_font_path("reader");
        app_font_activate_system();
        saved = UI_LANG_CN;
        saved_step = SETUP_HOME;
        boot(&c);
        assert(step == SETUP_FONT && !installed);
        saved_step = SETUP_LANGUAGE;
        actual_preset = APP_HOME_PRESET_CLASSIC;
        app_home_grid_preset(actual_preset, &actual_grid);
        test_status = (wifi_transfer_status_t){0};
        boot(&c);
        hit(&c, 55, language_row(l).y + 25);
        assert(saved == UI_LANG_CN);
        app_setup.render(&c, NULL);
        assert(!strcmp(heading, ((const char*[]){ "系统语言", "系統語言", "System language" })[l]));
        hit(&c, 55, 1040);
        assert((int)saved == l && saved_step == SETUP_WIFI);
        boot(&c);
        app_setup.render(&c, NULL);
        assert(!strcmp(heading, "Wi-Fi") && !strcmp(counter, "02 / 04"));
        int start = downloads;
        save_failed = true;
        app_back_result_t back = app_setup.edge_back(&c);
        assert(!back.accepted && back.redraw == APP_REDRAW_PAGE && step == SETUP_WIFI && notice && !c.request_app);
        save_failed = false; back = app_setup.edge_back(&c);
        assert(back.accepted && back.redraw == APP_REDRAW_PAGE && !notice);
        assert(saved_step == SETUP_LANGUAGE);
        hit(&c, 55, 1040);
        assert(saved_step == SETUP_WIFI);
        hit(&c, action_rect(true).x + 32, 1064);
        assert(c.request_app == &transfer && saved_step == SETUP_WIFI);
        test_status.network_ready = true;
        test_status.mode = WIFI_TRANSFER_MODE_AP;
        app_setup.on_exit(&c);
        c.request_app = NULL;
        app_setup.on_enter(&c);
        assert(!wifi_ready && step == SETUP_WIFI && downloads == start);
        if (l == UI_LANG_EN) {
            hit(&c, action_rect(true).x + 32, 1064);
            assert(c.request_app == &transfer);
            app_setup.on_exit(&c);
            c.request_app = NULL;
            wifi_success = true;
            test_status.mode = WIFI_TRANSFER_MODE_STA;
            app_setup.on_enter(&c);
            assert(!wifi_success);
        } else {
            if (l == UI_LANG_TW) {
                test_status.mode = WIFI_TRANSFER_MODE_STA;
                c.now_ms += 1000;
                assert(app_setup.on_tick(&c) == APP_REDRAW_PAGE && wifi_ready);
                c.now_ms += 1000;
                assert(app_setup.on_tick(&c) == APP_REDRAW_NONE);
            }
            hit(&c, action_rect(wifi_ready).x + 32, 1064);
        }
        assert(saved_step == SETUP_FONT && downloads == start);
        hit(&c, 64, 64);
        assert(saved_step == SETUP_WIFI);
        hit(&c, action_rect(wifi_ready).x + 32, 1064);
        boot(&c);
        app_setup.render(&c, NULL);
        assert(step == SETUP_FONT && !strcmp(counter, "03 / 04") && downloads == start);
        hit(&c, action_rect(true).x + 32, 1064);
        job = FONT_BUSY;
        received = 9;
        c.now_ms += 499;
        assert(app_setup.on_tick(&c) == APP_REDRAW_NONE);
        c.now_ms++;
        int painted = meter_paints;
        assert(
            app_setup.on_tick(&c) == APP_REDRAW_AREA && progress == 5 &&
            meter_paints == painted + 1);
        EpdRect a = app_setup.area_hint(&c);
        assert(
            a.x == meter.x && a.y == meter.y && a.width == meter.width && a.height == meter.height);
        c.now_ms += 500;
        assert(app_setup.on_tick(&c) == APP_REDRAW_NONE);
        received = 99;
        assert(app_setup.on_tick(&c) == APP_REDRAW_AREA && progress == 95);
        job = FONT_NO_CARD;
        app_setup.on_tick(&c);
        assert(!c.request_app && downloads == start + 1);
        hit(&c, action_rect(true).x + 32, 1064);
        job = FONT_NEEDS_WIFI;
        app_setup.on_tick(&c);
        assert(c.request_app == &transfer);
        app_setup.on_exit(&c);
        c.request_app = NULL;
        app_setup.on_enter(&c);
        assert(downloads == start + 2);
        boot(&c);
        assert(downloads == start + 2);
        // 旧跳过区域也只能开始或取消安装。/ The former skip target can only start or cancel.
        int old_skip_x = l == UI_LANG_EN ? 500 : 80;
        hit(&c, old_skip_x, 1064);
        assert(pending && saved_step == SETUP_FONT);
        hit(&c, old_skip_x, 1064);
        assert(!pending && !installed && saved_step == SETUP_FONT);
        font_job_state_t errors[] = { FONT_NO_SPACE, FONT_CONFLICT, FONT_FAILED, FONT_CANCELLED };
        for (unsigned i = 0; i < sizeof(errors) / sizeof(errors[0]); ++i) {
            hit(&c, 342, 1064);
            job = errors[i];
            assert(app_setup.on_tick(&c) == APP_REDRAW_PAGE && !pending && !installed);
            assert(step == SETUP_FONT && saved_step == SETUP_FONT && !c.request_app);
        }
        job = FONT_READY;
        bool* failures[] = { &fallback, &fail_system, &fail_reading };
        for (unsigned i = 0; i < sizeof(failures) / sizeof(failures[0]); ++i) {
            *failures[i] = true;
            hit(&c, 342, 1064);
            assert(app_setup.on_tick(&c) == APP_REDRAW_PAGE && !pending && !installed);
            assert(!strcmp(notice, fallback ? "字体无法加载" : "保存失败，请重试"));
            assert(!strcmp(system_face, "original") && !strcmp(reading_face, "reader"));
            assert(step == SETUP_FONT && saved_step == SETUP_FONT && !c.request_app);
            *failures[i] = false;
        }
        hit(&c, 342, 1064);
        assert(app_setup.on_tick(&c) == APP_REDRAW_PAGE && installed && !pending);
        assert(!strcmp(system_face, "font") && !strcmp(reading_face, "font"));
        hit(&c, 342, 1064);
        assert(saved_step == SETUP_HOME);
        app_setup.on_media_lost(&c);
        assert(step == SETUP_FONT && !installed);
        live_face = "builtin";
        boot(&c);
        assert(step == SETUP_FONT && !installed);
        hit(&c, 342, 1064);
        assert(app_setup.on_tick(&c) == APP_REDRAW_PAGE && installed);
        hit(&c, 342, 1064);
        assert(saved_step == SETUP_HOME);
        boot(&c);
        int old = writes;
        assert(selected_preset == APP_HOME_PRESET_CLASSIC);
        assert(hit(&c, preset_row(APP_HOME_PRESET_DUAL_COL).x + 80, preset_row(APP_HOME_PRESET_DUAL_COL).y + 40) == APP_REDRAW_PAGE);
        assert(selected_preset == APP_HOME_PRESET_DUAL_COL && writes == old);
        hit(&c, preset_row(APP_HOME_PRESET_STAGGERED).x + 80, preset_row(APP_HOME_PRESET_STAGGERED).y + 40);
        assert(selected_preset == APP_HOME_PRESET_STAGGERED);
        hit(&c, 64, 64);
        assert(step == SETUP_FONT && saved_step == SETUP_FONT);
        assert(installed);
        hit(&c, 342, 1064);
        assert(step == SETUP_HOME);
        hit(&c, 55, 1040);
        assert(
            actual_preset == APP_HOME_PRESET_STAGGERED &&
            writes == old + 1 && c.request_app == &home && saved_step == SETUP_DONE);
        app_setup_start(APP_SETUP_LANGUAGE_ONLY);
        app_setup.on_enter(&c);
        c.request_app = NULL;
        hit(&c, 55, 1040);
        assert(saved_step == SETUP_DONE && c.request_app == &settings_page && !returning_from_wifi);
        app_setup_start(APP_SETUP_REPLAY);
        assert((int)preview == l);
        app_setup.on_enter(&c);
        assert(selected_preset == actual_preset);
        c.request_app = NULL; saved_step = SETUP_WIFI; save_failed = true;
        back = app_setup.edge_back(&c);
        assert(!back.accepted && back.redraw == APP_REDRAW_PAGE && notice && !c.request_app);
        save_failed = false; back = app_setup.edge_back(&c);
        assert(back.accepted && back.redraw == APP_REDRAW_NONE && c.request_app == &settings_page);
        c.request_app = NULL;
        app_setup_start(APP_SETUP_REPLAY);
        app_setup.on_enter(&c);
        hit(&c, 342, 1064);
        assert(step == SETUP_WIFI);
        hit(&c, action_rect(wifi_ready).x + 32, 1064);
        assert(step == SETUP_FONT && !installed);
        hit(&c, old_skip_x, 1064);
        assert(step == SETUP_FONT && pending && !c.request_app);
        app_setup.on_exit(&c);
        saved_step = SETUP_DONE;
        app_settings_set_system_font_path("original");
        app_settings_set_font_path("reader");
        c.request_app = NULL;
        app_setup_start(APP_SETUP_FONT_ONLY);
        app_setup.on_enter(&c);
        hit(&c, 342, 1064);
        job = FONT_READY;
        assert(app_setup.on_tick(&c) == APP_REDRAW_PAGE && installed && !pending);
        assert(!strcmp(system_face, "font") && !strcmp(reading_face, "font"));
        assert(saved_step == SETUP_DONE);
        int done = downloads;
        hit(&c, 342, 1064);
        assert(downloads == done);
        app_setup.on_media_lost(&c);
        assert(!installed);
        c.request_app = NULL;
        hit(&c, 342, 1064);
        job = FONT_NEEDS_WIFI;
        assert(app_setup.on_tick(&c) == APP_REDRAW_NONE && c.request_app == &transfer);
        app_setup.on_exit(&c);
        c.request_app = NULL;
        wifi_success = true;
        test_status = (wifi_transfer_status_t){ .mode=WIFI_TRANSFER_MODE_STA, .network_ready=true };
        app_setup.on_enter(&c);
        assert(step == SETUP_FONT && pending && !wifi_success && downloads == done + 2);
        app_setup.on_before_lock(&c);
        assert(!pending);

    }
    puts(
        "PASS: three locales, Wi-Fi return, required font, dual settings, retry, resume and replay");
}
