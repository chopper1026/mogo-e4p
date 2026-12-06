#!/usr/bin/env python3
"""中文：执行真实日志调试子页（系统日志 + 电量校准日志）渲染、几何与交互回归。
English: Exercise real Settings Power-Log subpage (system log + batt.log) pure rendering, layout bounds and touch interactions.
"""
from pathlib import Path
import subprocess
import tempfile

from home_cover_cache_host_test import function
from run_reader_baseline import toolchain

ROOT = Path(__file__).resolve().parents[1]

unit = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "system_log.h"
#include "ui_locale.h"
#include "ui_nav_layout.h"

#define EPD_DRAW_ALIGN_LEFT 0
#define UI_GRAY_WHITE 0xff
#define UI_GRAY_BLACK 0
#define ESP_OK 0
#define ESP_MAC_WIFI_STA 1
#define APP_REDRAW_NONE 0
#define APP_REDRAW_PAGE 1
typedef int app_redraw_t;
typedef struct { int x, y, width, height; } EpdRect;

static char s_notice[96];
static system_log_status_t s_syslog_ui;
static bool s_syslog_clear_confirm;
static int64_t s_syslog_next_ms;
static char s_power_log_mac[sizeof("00:00:00:00:00:00")];
static const EpdRect s_syslog_toggle_rect = {36, 268, 612, 126};
static const EpdRect s_syslog_clear_rect = {36, 564, 612, 74};
static const EpdRect s_battlog_toggle_rect = {36, 750, 612, 126};

static bool g_sys_log_on;
static bool g_batt_log_on;
static bool g_clear_ok = true;
static bool g_in_render;
static bool g_mac_ok = true;
static unsigned g_mac_reads;
static unsigned g_refresh_calls, g_clear_calls, g_sys_toggles, g_batt_toggles;
static system_log_status_t g_live_status;

static char g_painted[4096];
static EpdRect g_boxes[32];
static unsigned g_box_count;

static void append_text(const char *s) {
    assert(strlen(g_painted) + strlen(s) + 2 < sizeof(g_painted));
    strcat(g_painted, s);
    strcat(g_painted, "\n");
}

static void record_top_box(EpdRect r) {
    assert(r.x >= 36 && r.x + r.width <= 648);
    assert(r.y >= 174 && r.y + r.height <= UI_NAV_TOP);
    for (unsigned i = 0; i < g_box_count; ++i) {
        const EpdRect o = g_boxes[i];
        const bool overlap = r.x < o.x + o.width && r.x + r.width > o.x &&
                             r.y < o.y + o.height && r.y + r.height > o.y;
        assert(!overlap);
    }
    assert(g_box_count < sizeof(g_boxes) / sizeof(g_boxes[0]));
    g_boxes[g_box_count++] = r;
}

static int esp_read_mac(uint8_t *out, int type) {
    assert(!g_in_render && type == ESP_MAC_WIFI_STA);
    ++g_mac_reads;
    if (!g_mac_ok) return -1;
    const uint8_t mac[] = {0x02, 0x0a, 0x00, 0xb4, 0xce, 0xf9};
    memcpy(out, mac, sizeof(mac));
    return ESP_OK;
}

static bool app_settings_sys_log(void) { return g_sys_log_on; }
static void app_settings_set_sys_log(bool on) {
    assert(!g_in_render);
    ++g_sys_toggles;
    g_sys_log_on = on;
    g_live_status.enabled = on;
}
static bool app_settings_batt_log(void) { return g_batt_log_on; }
static void app_settings_set_batt_log(bool on) {
    assert(!g_in_render);
    ++g_batt_toggles;
    g_batt_log_on = on;
}
void system_log_refresh_sizes(void) {
    assert(!g_in_render);
    ++g_refresh_calls;
}
void system_log_get_status(system_log_status_t *out) { *out = g_live_status; }
bool system_log_clear(void) {
    assert(!g_in_render);
    ++g_clear_calls;
    if (g_clear_ok) {
        g_live_status.current_bytes = 0;
        g_live_status.backup_bytes = 0;
        g_live_status.written_lines = 0;
        g_live_status.dropped_lines = 0;
        g_live_status.dropped_critical = 0;
        g_live_status.io_errors = 0;
    }
    return g_clear_ok;
}

static void back_header(uint8_t *fb, const char *title) { (void)fb; append_text(title); }
static void section(uint8_t *fb, int y, const char *title) {
    (void)fb;
    record_top_box((EpdRect){40, y - 2, 604, 40});
    append_text(title);
}
static void setting_toggle(uint8_t *fb, int y, const char *title, const char *detail, bool active) {
    (void)fb;
    (void)active;
    record_top_box((EpdRect){36, y, 612, 126});
    append_text(title);
    append_text(detail);
}
static void settings_card(uint8_t *fb, EpdRect r, int radius, uint8_t fill, uint8_t edge) {
    (void)fb; (void)radius; (void)edge;
    assert(fill == UI_GRAY_WHITE);
    record_top_box(r);
}
static void ui_text_box(uint8_t *fb, EpdRect r, int px, const char *s, int align, bool inverted) {
    (void)fb; (void)px; (void)inverted;
    assert(align == EPD_DRAW_ALIGN_LEFT);
    assert(r.x >= 36 && r.x + r.width <= 648);
    assert(r.y >= 174 && r.y + r.height <= UI_NAV_TOP);
    if (r.y >= 896) record_top_box(r);
    append_text(s);
}
static void ui_draw_button(uint8_t *fb, EpdRect r, const char *label, bool active) {
    (void)fb; (void)active;
    record_top_box(r);
    append_text(label);
}
static void ui_nav_draw(uint8_t *fb, int page) { (void)fb; assert(page == 3); }
static bool ui_rect_hit(EpdRect r, int x, int y) {
    return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
}
'''

source = ROOT / "main/apps/app_device_settings.c"
for name in ("power_log_enter", "power_log_render", "power_log_touch"):
    unit += function(name, source) + "\n"

unit += r'''
static void paint_check(void) {
    uint8_t fb = 0;
    g_painted[0] = '\0';
    g_box_count = 0;
    g_in_render = true;
    power_log_render(&fb);
    g_in_render = false;
}

int main(void) {
    // 1. TF 未挂载态：纯绘制、点击清空给出提示且不触发确认或清空调用。
    // 1. Unmounted SD state: pure paint, tapping Clear shows notice without arming confirm.
    g_live_status = (system_log_status_t){.enabled = false, .sd_ready = false};
    power_log_enter(1000);
    assert(g_mac_reads == 1 && s_syslog_next_ms == 3000);
    paint_check();
    assert(g_refresh_calls == 1 && g_clear_calls == 0);
    assert(strstr(g_painted, "本机 Wi-Fi MAC 地址：02:0A:00:B4:CE:F9\n"));
    assert(power_log_touch(100, 1060) == APP_REDRAW_NONE);
    assert(strstr(g_painted, "日志调试") && strstr(g_painted, "系统日志") && strstr(g_painted, "电量校准日志"));
    assert(strstr(g_painted, "TF 卡未挂载，插卡后自动写入"));
    assert(strstr(g_painted, "清空系统日志"));

    assert(power_log_touch(100, 580) == APP_REDRAW_PAGE);
    assert(!s_syslog_clear_confirm && g_clear_calls == 0 && strstr(s_notice, "TF 卡未挂载"));
    paint_check();
    assert(strstr(g_painted, "TF 卡未挂载"));

    // 2. 开启系统日志、KB 显示与丢行告警显示。
    // 2. Toggle system log on, verify KB stats and drop/IO warning display.
    g_live_status = (system_log_status_t){
        .enabled = false, .sd_ready = true,
        .current_bytes = 20480, .backup_bytes = 4096,
        .written_lines = 321, .dropped_lines = 2, .dropped_critical = 1, .io_errors = 4,
    };
    assert(power_log_touch(100, 300) == APP_REDRAW_PAGE);
    assert(g_sys_log_on && g_sys_toggles == 1 && g_refresh_calls == 2 && !s_notice[0]);
    paint_check();
    assert(strstr(g_painted, "日志占用 24 KB · 已写 321 行"));
    assert(strstr(g_painted, "跳过 3 · 写入失败 4"));

    // 3. MB 显示（>= 1 MiB）与无异常时的路径提示。
    // 3. MB formatting (>= 1 MiB) and normal path hint when no drops/errors.
    s_syslog_ui.current_bytes = 2 * 1024 * 1024;
    s_syslog_ui.backup_bytes = 512 * 1024;
    s_syslog_ui.dropped_lines = 0;
    s_syslog_ui.dropped_critical = 0;
    s_syslog_ui.io_errors = 0;
    paint_check();
    assert(strstr(g_painted, "日志占用 2.5 MB · 已写 321 行"));
    assert(strstr(g_painted, "保存至 /logs/sys.log，支持 WiFi 传书下载"));

    // 4. 清空系统日志二次确认：点外取消，连续两次点击才执行清空。
    // 4. Two-tap clear confirmation: outside tap cancels; second tap clears.
    assert(power_log_touch(100, 580) == APP_REDRAW_PAGE && s_syslog_clear_confirm && g_clear_calls == 0);
    paint_check();
    assert(strstr(g_painted, "再次点击确认清空"));
    assert(power_log_touch(10, 580) == APP_REDRAW_PAGE && !s_syslog_clear_confirm && g_clear_calls == 0);

    assert(power_log_touch(100, 580) == APP_REDRAW_PAGE && s_syslog_clear_confirm);
    assert(power_log_touch(100, 580) == APP_REDRAW_PAGE && !s_syslog_clear_confirm && g_clear_calls == 1);
    assert(strstr(s_notice, "系统日志已清空") && s_syslog_ui.current_bytes == 0 && s_syslog_ui.written_lines == 0);

    // 5. 清空失败反馈。/ 5. Clear failure feedback.
    g_clear_ok = false;
    assert(power_log_touch(100, 580) == APP_REDRAW_PAGE && s_syslog_clear_confirm);
    assert(power_log_touch(100, 580) == APP_REDRAW_PAGE && !s_syslog_clear_confirm && g_clear_calls == 2);
    assert(strstr(s_notice, "清空失败，请检查 TF 卡"));

    // 6. 电量校准日志开关独立且会取消系统日志清空确认。
    // 6. Battery log toggle is independent and cancels system-log clear confirmation.
    assert(power_log_touch(100, 580) == APP_REDRAW_PAGE && s_syslog_clear_confirm);
    assert(power_log_touch(100, 780) == APP_REDRAW_PAGE && !s_syslog_clear_confirm);
    assert(g_batt_log_on && g_batt_toggles == 1 && g_sys_log_on);
    assert(power_log_touch(100, 950) == APP_REDRAW_NONE);

    // 7. 失败重进不复用旧地址；同页重复绘制不重新读 MAC。
    // 7. Failed re-entry discards a stale MAC; repeated rendering never reads it again.
    assert(g_mac_reads == 1);
    g_mac_ok = false;
    power_log_enter(3000);
    paint_check();
    assert(g_mac_reads == 2 && s_syslog_next_ms == 5000);
    assert(strstr(g_painted, "本机 Wi-Fi MAC 地址：暂不可用\n"));
    assert(!strstr(g_painted, "02:0A:00:B4:CE:F9"));

    puts("PASS: power-log UI MAC entry/fallback, pure render, bounds, log stats, two-tap clear and independent toggles");
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="system-log-ui-") as folder:
    work = Path(folder)
    env, compiler = toolchain(work)
    source_c, binary = work / "test.c", work / "test"
    source_c.write_text(unit)
    subprocess.run(
        compiler + [
            "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
            "-I" + str(ROOT / "main/diagnostics"),
            "-I" + str(ROOT / "main/ui"),
            str(source_c), "-o", str(binary),
        ],
        cwd=ROOT,
        env=env,
        check=True,
    )
    subprocess.run([str(binary)], cwd=ROOT, env=env, check=True)
