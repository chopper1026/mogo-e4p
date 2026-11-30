#!/usr/bin/env python3
"""中文：用模拟推屏/时钟验证真实同步页交互、交换前握手、连接收尾时序，并校验原生 684x1216 全流程渲染。
English: Exercise the real sync UI, start handshake and connection shutdown against a fake display/clock, plus native 684x1216 full-flow raster checks.
"""
import argparse
import re
import subprocess
import tempfile
from pathlib import Path

from PIL import Image
import file_ui_host_test as files_native
import reader_title_style_preview as host
from reader_title_style_preview import function
from run_reader_baseline import toolchain

ROOT = Path(__file__).resolve().parents[1]
SERVICE = ROOT / "main/services/read_sync.c"
UI = ROOT / "main/apps/reading_sync_ui.c"
WIFI = ROOT / "components/wifi_transfer/wifi_transfer.c"

STUBS = r'''
#include <arpa/inet.h>
#include <assert.h>
#include <errno.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include "read_sync.h"
#include "ui_locale.h"

typedef struct { int x,y,width,height; } EpdRect;
typedef enum { APP_REDRAW_NONE, APP_REDRAW_AREA, APP_REDRAW_PAGE, APP_REDRAW_DONE } app_redraw_t;
typedef struct { app_redraw_t redraw; bool accepted; } app_back_result_t;
typedef enum { APP_HORIZONTAL_DEFAULT, APP_HORIZONTAL_LOCAL, APP_HORIZONTAL_TABS, APP_HORIZONTAL_BLOCK } app_horizontal_zone_t;
typedef struct { uint8_t* fb; void* hl; bool request_return; } app_ctx_t;
typedef struct { int type,x0,y0,x,y; } ui_gesture_event_t;
typedef struct { char ssid[33]; int8_t rssi; } wifi_transfer_network_t;
typedef int ui_icon_t;
enum {
    WIFI_TRANSFER_SCAN_MAX = 16,
    EPD_DRAW_ALIGN_CENTER = 0,
    EPD_DRAW_ALIGN_LEFT,
    EPD_DRAW_ALIGN_RIGHT,
    UI_GESTURE_TAP = 1,
    UI_GESTURE_SWIPE_L = 2,
    UI_GESTURE_SWIPE_R = 3,
    ESP_OK = 0,
    UI_LOCK_WIDTH = 684,
    UI_GRAY_WHITE = 0xFF,
    UI_GRAY_LIGHT = 0x90,
    UI_GRAY_BLACK = 0x00,
    DISPLAY_REFRESH_FEEDBACK = 1,
    DISPLAY_REFRESH_DEFAULT = 0,
    UI_ICON_FOLDER_SYNC = 1,
    UI_ICON_WIFI,
    UI_ICON_RADIO_TOWER,
    UI_ICON_SEARCH,
    UI_ICON_CHEVRON_LEFT,
    UI_ICON_CHEVRON_RIGHT,
    UI_ICON_LOCK,
    UI_ICON_CHECK,
};
#define pdMS_TO_TICKS(ms) (ms)
#define portENTER_CRITICAL(lock) ((void)0)
#define portEXIT_CRITICAL(lock) ((void)0)
#define WIFI_TRANSFER_SYNC_SSID_PREFIX "mogo-sync-"
#define OFFER "MOGO-RS2!"
#define OFFER_SIZE (sizeof(OFFER) + RS_DEVICE_NAME_CAP)
#define FINISH_TIMEOUT_MS 8000
#define FIN_DRAIN_MS 1000

static atomic_bool stop, confirmed, scan_presented;
static atomic_bool exchange_active, refresh_pause_req, worker_paused;
static bool host, ap, drive_ui, cancel_in_wait, screen_guarded, is_sync_screen, has_counts;
static bool park_worker_on_pause, saw_progress_text;
static unsigned messages, draws, area_draws, progress_draws, selected_calls, connect_calls, scan_calls, stop_calls;
static uint32_t peer, local, mask, connected_to;
static char started_ssid[33];
static bool saw_device_name, saw_device_ip;
static rs_status_t status;
static int64_t clock_ms, io_until;
static bool finish_frames_ok;
static app_ctx_t ctx;

static int64_t now(void) { return clock_ms; }
static void phase(rs_phase_t p) { status.phase = p; }
static void vTaskDelay(int ms);
void read_sync_status(rs_status_t* dst) { *dst = status; }
void read_sync_confirm(void) { atomic_store(&confirmed, true); }
void read_sync_stop(void) { ++stop_calls; atomic_store(&stop, true); }
bool read_sync_start(bool a, bool b, const char* c) {
    assert(!a && b && c);
    strcpy(started_ssid, c);
    status.phase = RS_WIFI;
    return true;
}
static int ready(int fd, bool writing) {
    assert(!writing);
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval t = { 0 };
    clock_ms += 100;
    return select(fd + 1, &set, NULL, NULL, &t);
}
bool rs_exchange_finish(rs_link_t* link, bool is_host) {
    assert(link->fd >= 0 && is_host == host && io_until == clock_ms + FINISH_TIMEOUT_MS);
    return finish_frames_ok;
}
static int select_peer(uint32_t* ip) { (void)ip; selected_calls++; return 4; }
static int connect_peer(uint32_t ip) { connected_to = ip; connect_calls++; return 3; }
bool rs_message(rs_link_t* link, void* data, size_t len, bool writing) {
    (void)link;
    assert(len == 1 && writing == host);
    assert(atomic_load(&scan_presented) == host && screen_guarded == host);
    if (writing) assert(*(uint8_t*)data == 1);
    else *(uint8_t*)data = 1;
    messages++;
    return true;
}
static const char* app_settings_device_name(void) { return "卧室阅读器"; }
static void ttf_font_cache_clear(void) {}
static bool usb_storage_active(void) { return false; }
static bool storage_jobs_quiesce(int ms) { return ms > 0; }
static bool app_book_flush_for_sync(void) { return true; }
static int network_service_scan_sync_hotspots(wifi_transfer_network_t* net, size_t* n) {
    ++scan_calls;
    strcpy(net[0].ssid, "mogo-1234"); net[0].rssi = -50;
    strcpy(net[1].ssid, "mogo-sync-AB12"); net[1].rssi = -55;
    strcpy(net[2].ssid, "mogo-sync-NOT!"); net[2].rssi = -65;
    *n = 3;
    return ESP_OK;
}
static void ui_clear_page(uint8_t* fb) { (void)fb; is_sync_screen = has_counts = false; }
static void ui_clear_rect_fast(uint8_t* fb, EpdRect r) { (void)fb; (void)r; }
static void ui_fill_rect_fast(EpdRect r, uint8_t gray, uint8_t* fb) { (void)r; (void)gray; (void)fb; }
static void ui_fill_round_rect(uint8_t* fb, EpdRect r, int rad, uint8_t c) { (void)fb; (void)r; (void)rad; (void)c; }
static void ui_draw_round_rect(uint8_t* fb, EpdRect r, int rad, uint8_t c) { (void)fb; (void)r; (void)rad; (void)c; }
static void ui_draw_control_frame(uint8_t* fb, EpdRect r, int rad, uint8_t c) { (void)fb; (void)r; (void)rad; (void)c; }
static void epd_fill_circle(int x, int y, int r, uint8_t c, uint8_t* fb) { (void)x; (void)y; (void)r; (void)c; (void)fb; }
static void epd_draw_circle(int x, int y, int r, uint8_t c, uint8_t* fb) { (void)x; (void)y; (void)r; (void)c; (void)fb; }
static uint8_t ui_read_pixel(const uint8_t* fb, int x, int y) { (void)fb; (void)x; (void)y; return 15; }
static void epd_draw_pixel(int x, int y, uint8_t c, uint8_t* fb) { (void)x; (void)y; (void)c; (void)fb; }
static void ui_draw_icon(uint8_t* fb, int cx, int cy, int sz, ui_icon_t icon, uint8_t g) { (void)fb; (void)cx; (void)cy; (void)sz; (void)icon; (void)g; }
static void ui_nav_status(uint8_t* fb) { (void)fb; }
static void ui_nav_back(uint8_t* fb, int x, int y) { (void)fb; (void)x; (void)y; }
static int ui_text_effective_px(int px) { return px; }
static int ui_text_fit_px(int px, int w, int h, const char* str) { (void)w; (void)h; (void)str; return px; }
static int ui_text_fixed_width_px(int px, const char* str) { return (int)strlen(str) * px / 2; }
static void observe_text(const char* str) {
    if (!str) return;
    is_sync_screen |= !strcmp(str, "正在比对并同步");
    has_counts |= !strcmp(str, "3/3");
    saw_device_name |= !strcmp(str, "书房阅读器");
    saw_device_ip |= !strcmp(str, "192.168.4.3");
    saw_progress_text |= (strstr(str, "62%") != NULL || strstr(str, "活着") != NULL ||
                          strstr(str, "已同步") != NULL || strstr(str, "已校验") != NULL);
}
static void ui_text_fixed_vc(uint8_t* fb, int x, int y, int px, const char* str, int align, bool inv) {
    (void)fb; (void)x; (void)y; (void)px; (void)align; (void)inv;
    observe_text(str);
}
static void ui_text_box(uint8_t* fb, EpdRect r, int px, const char* str, int align, bool inv) {
    (void)fb; (void)r; (void)px; (void)align; (void)inv;
    observe_text(str);
}
static void ui_text_value_box(uint8_t* fb, EpdRect r, int px, const char* str, int align, bool inv) {
    (void)fb; (void)r; (void)px; (void)align; (void)inv;
    observe_text(str);
}
static bool ui_rect_hit(EpdRect r, int x, int y) {
    return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
}
static int update_display_fast_page(void* hl) {
    (void)hl;
    assert(is_sync_screen && !has_counts && !atomic_load(&scan_presented));
    draws++;
    return 1;
}
static int display_refresh_area(void* hl, int kind, EpdRect area, int opts) {
    (void)hl; (void)opts;
    assert(kind == DISPLAY_REFRESH_FEEDBACK);
    if (area.y == 220) {
        assert(area.width == 612);
        area_draws++;
    } else {
        // 同步进度局刷必须先让工作线程停在安全检查点。
        // Sync progress partial DU refresh must run only while the worker is parked.
        assert(area.x == 52 && area.y == 506 && area.width == 580 && area.height == 232);
        assert(atomic_load(&refresh_pause_req) && atomic_load(&worker_paused));
        progress_draws++;
    }
    return 2;
}
static void guard_draw_result(void* hl, int error) {
    (void)hl;
    if (error == 1) {
        assert(!atomic_load(&scan_presented));
        screen_guarded = true;
    } else {
        assert(error == 2);
    }
}
'''

CASES = r'''
static void vTaskDelay(int ms) {
    clock_ms += ms;
    if (atomic_load(&refresh_pause_req)) {
        if (park_worker_on_pause) atomic_store(&worker_paused, true);
        return;
    }
    if (cancel_in_wait) { reading_sync_ui_stop(); return; }
    if (!drive_ui) return;
    assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_PAGE);
    assert(!atomic_load(&scan_presented));
    assert(!reading_sync_ui_present(&ctx, APP_REDRAW_NONE));
    assert(reading_sync_ui_present(&ctx, APP_REDRAW_PAGE));
    assert(!reading_sync_ui_present(&ctx, APP_REDRAW_PAGE));
}
static app_redraw_t tap_at(int x, int y) {
    const ui_gesture_event_t tap = { .type = UI_GESTURE_TAP, .x0 = x, .y0 = y, .x = x, .y = y };
    return reading_sync_ui_tap(&ctx, &tap);
}
static app_redraw_t tap_rect(EpdRect r) {
    return tap_at(r.x + r.width / 2, r.y + r.height / 2);
}
static void fixture(bool as_host) {
    reading_sync_ui_enter();
    host = as_host; drive_ui = true; cancel_in_wait = false; park_worker_on_pause = true;
    atomic_store(&stop, false);
    atomic_store(&confirmed, false);
    atomic_store(&scan_presented, false);
    atomic_store(&exchange_active, false);
    atomic_store(&refresh_pause_req, false);
    atomic_store(&worker_paused, false);
    s_active = true; s_creating = as_host; s_page = PAGE_SESSION;
    status = (rs_status_t){ .phase = as_host ? RS_CONFIRM : RS_PAIR };
    clock_ms = 0;
    assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_PAGE);
    draws = messages = area_draws = progress_draws = 0; screen_guarded = false;
    ctx.request_return = false;
}
static void exchange_ok(bool as_host, rs_phase_t outcome) {
    fixture(as_host);
    if (as_host) {
        status.remote = (rs_peer_t){ .ip = "192.168.4.3", .name = "书房阅读器" };
        s_status.remote = status.remote;
        saw_device_name = saw_device_ip = false;
        reading_sync_ui_draw(NULL);
        assert(saw_device_name && saw_device_ip && !atomic_load(&confirmed));
        assert(tap_rect(primary_footer_rect()) == APP_REDRAW_DONE && atomic_load(&confirmed));
        assert(!atomic_load(&scan_presented) && draws == 0);
    } else {
        // 加入方握手拿到对端名称时，RS_PAIR 内只刷新一次以展示创建方名。
        // On joiner, peer name arrival during RS_PAIR refreshes once to show the host name.
        status.remote = (rs_peer_t){ .ip = "192.168.4.1", .name = "书房阅读器" };
        assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_PAGE);
        assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_NONE);
    }
    rs_link_t link = { 0 };
    assert(begin_exchange(&link) && screen_guarded && draws == 1 && messages == 1);
    // 同步期间边缘返回应被拦截防误触。
    // Edge back is guarded during active sync.
    assert(!reading_sync_ui_back(&ctx, true).accepted);
    atomic_store(&exchange_active, true);

    // 同步开始后短时间内（<300ms）频繁进度更新应被节流合并，不触发逐本刷新。
    // Rapid progress updates within the throttle window are coalesced without per-book redraws.
    for (unsigned i = 1; i <= 3; i++) {
        clock_ms += 50;
        status.counts = (rs_counts_t){ .total = 3, .completed = i, .updated = i, .skipped = 1 };
        status.progress = (rs_progress_t){
            .stage = RS_STAGE_HASH, .scanned = 10, .hash_done = i, .hash_total = 10,
            .current_book = "三体",
        };
        assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_NONE);
    }
    assert(progress_draws == 0 && draws == 1);

    // 超过阶段切换间隔（>=300ms）后，仅局部 DU 刷新进度子区，且先暂停工作线程再推屏。
    // Past the stage interval (>=300ms), run a partial DU refresh while the worker is parked.
    clock_ms += 300;
    saw_progress_text = false;
    assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_AREA);
    assert(reading_sync_ui_present(&ctx, APP_REDRAW_AREA));
    assert(progress_draws == 1 && draws == 1 && saw_progress_text);
    assert(!atomic_load(&refresh_pause_req));
    atomic_store(&worker_paused, false);

    // 同一阶段内 <1200ms 不重复局刷；满 1200ms 后允许下一次局刷。
    // Within the same stage, suppress refreshes under 1200ms and permit again at 1200ms.
    clock_ms += 600;
    status.progress.hash_done = 5;
    assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_NONE);
    clock_ms += 650;
    status.progress = (rs_progress_t){
        .stage = RS_STAGE_SYNC, .scanned = 320, .hash_done = 320, .hash_total = 320,
        .sync_done = 198, .sync_total = 320, .updated = 45, .current_book = "活着",
    };
    saw_progress_text = false;
    assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_AREA);
    assert(reading_sync_ui_present(&ctx, APP_REDRAW_AREA));
    assert(progress_draws == 2 && saw_progress_text && !atomic_load(&refresh_pause_req));
    atomic_store(&worker_paused, false);

    // 若工作线程未能在超时前暂停（或已退出交换期），必须跳过局刷，绝不并发推屏。
    // If the worker fails to park before timeout (or left exchange), skip the partial refresh.
    park_worker_on_pause = false;
    clock_ms += 1300;
    status.progress.sync_done = 250;
    assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_AREA);
    assert(reading_sync_ui_present(&ctx, APP_REDRAW_AREA));
    assert(progress_draws == 2 && !atomic_load(&refresh_pause_req));

    atomic_store(&exchange_active, false);
    park_worker_on_pause = true;
    clock_ms += 1300;
    status.progress.sync_done = 320;
    assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_AREA);
    assert(reading_sync_ui_present(&ctx, APP_REDRAW_AREA));
    assert(progress_draws == 2);

    status.phase = outcome;
    assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_PAGE);
    assert(s_status.counts.completed == 3 && s_status.counts.updated == 3 && s_status.counts.skipped == 1);
    assert(!reading_sync_ui_present(&ctx, APP_REDRAW_PAGE));
    reading_sync_ui_draw(NULL);
    assert(has_counts && !is_sync_screen);
    assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_NONE);
    if (outcome == RS_DONE) {
        assert(tap_rect(primary_footer_rect()) == APP_REDRAW_NONE && ctx.request_return);
    } else {
        assert(tap_rect(primary_footer_rect()) == APP_REDRAW_PAGE && s_page == PAGE_MENU && !ctx.request_return);
    }
}
static void discovery_and_ip(void) {
    fixture(false);
    local = inet_addr("192.168.4.2"); mask = inet_addr("255.255.255.0"); peer = 0;
    strcpy(status.ip, "192.168.4.2");
    status.phase = RS_DISCOVER;
    assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_PAGE);
    assert(!read_sync_choose("192.168.5.1") && !read_sync_choose("192.168.4.255"));
    assert(!read_sync_choose("bad") && !read_sync_choose("192.168.4.2"));
    status.peers[0] = (rs_peer_t){ .ip = "192.168.4.3", .name = "书房阅读器" };
    status.peers_n = 1;
    assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_PAGE);
    assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_NONE);
    saw_device_name = saw_device_ip = false;
    reading_sync_ui_draw(NULL);
    assert(saw_device_name && saw_device_ip);
    assert(tap_rect(discover_row_rect(0)) == APP_REDRAW_NONE && peer == inet_addr("192.168.4.3"));
    assert(s_page == PAGE_SESSION && !read_sync_choose("192.168.4.4"));
    peer = 0;

    // 打开手动输入 IP -> 返回不应终止会话，应回到发现列表。
    // Opening manual IP and going back must return to RS_DISCOVER without stopping the session.
    unsigned stops_before = stop_calls;
    assert(tap_rect(discover_manual_rect()) == APP_REDRAW_PAGE && s_page == PAGE_IP_INPUT);
    assert(reading_sync_ui_zone(200, 500) == APP_HORIZONTAL_BLOCK);
    app_back_result_t back = reading_sync_ui_back(&ctx, true);
    assert(back.accepted && back.redraw == APP_REDRAW_PAGE && s_page == PAGE_SESSION && s_active);
    assert(stop_calls == stops_before);

    // 再次进入手动输入 IP，验证网段快捷填入与局部刷新。
    // Re-enter IP input and verify subnet quick-fill plus partial-area refresh.
    assert(tap_rect(discover_manual_rect()) == APP_REDRAW_PAGE && s_page == PAGE_IP_INPUT);
    assert(tap_rect(ip_quick_rect()) == APP_REDRAW_PAGE && !strcmp(s_input, "192.168.4."));
    assert(tap_rect(ip_key_rect(0)) == APP_REDRAW_AREA && !strcmp(s_input, "192.168.4.1"));
    assert(reading_sync_ui_present(&ctx, APP_REDRAW_AREA) && area_draws == 1);
    assert(tap_rect(ip_key_rect(11)) == APP_REDRAW_AREA && !strcmp(s_input, "192.168.4."));
    assert(reading_sync_ui_present(&ctx, APP_REDRAW_AREA) && area_draws == 2);
    strcpy(s_input, "192.168.5.1");
    assert(tap_rect(ip_submit_rect()) == APP_REDRAW_AREA && s_page == PAGE_IP_INPUT && !peer && s_notice);
    assert(reading_sync_ui_present(&ctx, APP_REDRAW_AREA) && area_draws == 3);
    strcpy(s_input, "192.168.4.1");
    assert(tap_rect(ip_submit_rect()) == APP_REDRAW_NONE && s_page == PAGE_SESSION && peer == inet_addr("192.168.4.1"));

    char offer[OFFER_SIZE + 1] = OFFER;
    strcpy(offer + sizeof(OFFER), "书房阅读器");
    assert(valid_offer(offer, OFFER_SIZE));
    assert(!valid_offer(offer, OFFER_SIZE - 1) && !valid_offer(offer, OFFER_SIZE + 1));
    offer[7] = '1';
    assert(!valid_offer(offer, OFFER_SIZE));
    offer[7] = '2';
    memset(offer + sizeof(OFFER), 'x', RS_DEVICE_NAME_CAP);
    assert(!valid_offer(offer, OFFER_SIZE));
    strcpy(offer + sizeof(OFFER), "\xc0\xaf");
    assert(!valid_offer(offer, OFFER_SIZE));
    strcpy(offer + sizeof(OFFER), "\xe2\x80\xae");
    assert(!valid_offer(offer, OFFER_SIZE));
}
static void hotspot_deferred_and_direct(void) {
    reading_sync_ui_enter();
    assert(!s_hotspot_mode && reading_sync_ui_zone(200, 500) == APP_HORIZONTAL_TABS);
    assert(reading_sync_ui_step_tab(1) == APP_REDRAW_PAGE && s_hotspot_mode);
    assert(reading_sync_ui_step_tab(1) == APP_REDRAW_NONE);
    scan_calls = 0;
    // 点选加入同步（热点模式）先呈现搜索页，不阻塞点击；下一拍 tick 执行扫描。
    // Tapping Join in hotspot mode shows the scanning view immediately; tick runs the scan.
    assert(tap_rect(role_card_rect(1)) == APP_REDRAW_PAGE && s_page == PAGE_HOTSPOTS && s_hotspot_scan_pending && scan_calls == 0);
    assert(!reading_sync_ui_back(&ctx, true).accepted);
    assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_PAGE && !s_hotspot_scan_pending && scan_calls == 1 && s_hotspot_count == 1);
    assert(!strcmp(s_hotspots[0].ssid, "mogo-sync-AB12") && s_hotspots[0].rssi == -55);
    // 重新搜索按钮可再次延迟扫描。/ Rescan triggers another deferred scan.
    assert(tap_rect(hotspot_rescan_rect()) == APP_REDRAW_PAGE && s_hotspot_scan_pending);
    assert(reading_sync_ui_tick(clock_ms) == APP_REDRAW_PAGE && scan_calls == 2 && s_hotspot_count == 1);
    assert(tap_rect(hotspot_row_rect(0)) == APP_REDRAW_PAGE && s_page == PAGE_SESSION);
    assert(!strcmp(started_ssid, "mogo-sync-AB12") && s_status.phase == RS_WIFI);

    uint32_t gw = inet_addr("192.168.4.1"), remote = 0;
    host = false; ap = true;
    assert(connect_session_peer(0, &remote) == -1 && !connect_calls);
    assert(connect_session_peer(gw, &remote) == 3 && connect_calls == 1 && !selected_calls);
    assert(remote == gw && connected_to == gw && status.phase == RS_PAIR);
    ap = false;
    assert(connect_session_peer(gw, &remote) == 4 && selected_calls == 1 && connect_calls == 1);
}
static void finish_transport(void) {
    int fds[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
    rs_link_t link = { .fd = fds[0] };
    host = true; finish_frames_ok = false; clock_ms = 0;
    assert(!finish_exchange(&link) && clock_ms == 0);
    finish_frames_ok = true;
    assert(!finish_exchange(&link) && clock_ms == FINISH_TIMEOUT_MS);
    clock_ms = 0;
    assert(write(fds[1], "x", 1) == 1);
    assert(!finish_exchange(&link) && clock_ms == 100);
    clock_ms = 0;
    assert(!shutdown(fds[1], SHUT_WR));
    assert(finish_exchange(&link) && clock_ms == 100);
    close(fds[0]); close(fds[1]);

    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
    link.fd = fds[0]; host = false; clock_ms = 0; finish_frames_ok = false;
    assert(!finish_exchange(&link) && ready(fds[1], false) == 0);
    clock_ms = 0; finish_frames_ok = true;
    assert(finish_exchange(&link) && clock_ms == FIN_DRAIN_MS);
    unsigned char data;
    assert(recv(fds[1], &data, 1, MSG_DONTWAIT) == 0);
    close(fds[0]); close(fds[1]);

    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
    link.fd = fds[0]; host = true; clock_ms = 0;
    atomic_store(&stop, true);
    assert(!finish_exchange(&link) && clock_ms == 0);
    atomic_store(&stop, false);
    close(fds[0]); close(fds[1]);
}
int main(void) {
    exchange_ok(true, RS_DONE);
    exchange_ok(false, RS_FAILED);
    discovery_and_ip();
    hotspot_deferred_and_direct();
    finish_transport();
    rs_link_t link = { 0 };
    fixture(true);
    drive_ui = false;
    assert(!begin_exchange(&link) && clock_ms == 10000 && messages == 0 && draws == 0);
    fixture(false);
    cancel_in_wait = true;
    assert(!begin_exchange(&link) && messages == 1 && draws == 0);
    assert(!reading_sync_ui_present(&ctx, APP_REDRAW_PAGE));
    puts("reading sync UI: segmented mode, deferred hotspot scan, manual IP partial refresh & safe back, peer arrival, consent, display handoff, bounded close and cancellation passed");
    return 0;
}
'''


def run_logic_tests():
    with tempfile.TemporaryDirectory(prefix="read-sync-ui-") as tmp:
        source, binary = (Path(tmp) / name for name in ("ui.c", "ui"))
        service = "\n".join(function(name, SERVICE) for name in (
            "cancelled", "wait_for_scan_screen", "begin_exchange", "read_sync_scan_presented",
            "read_sync_pause_for_refresh", "read_sync_resume_after_refresh", "local_peer",
            "valid_name", "valid_offer", "read_sync_choose", "connect_session_peer",
            "wait_for_peer_fin", "finish_exchange"))
        service += "\n" + function("wifi_transfer_is_sync_ssid", WIFI)
        ui_source = re.sub(r'^#include ".*"\n', '', UI.read_text(), flags=re.M)
        source.write_text(STUBS + service + "\n" + ui_source + CASES)
        env, compiler = toolchain(Path(tmp))
        subprocess.run(compiler + ["-std=gnu11", "-Wall", "-Wextra", "-Werror",
                                   "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                                   "-I", str(SERVICE.parent), "-I", str(ROOT / "main/ui"),
                                   str(source), "-o", str(binary)], env=env, check=True)
        subprocess.run([str(binary)], env=env, check=True)


def raster_unit():
    # 复用原生 684x1216 字体与绘图环境，真实校验全部同步子页在中文与英文 100..200% 下的字框与像素。
    # Reuse native 684x1216 glyph/icon rendering to verify all sync views in zh-CN and English across 100..200%.
    import english_layout_host_test as en_host
    code = files_native.unit(False).split("typedef struct {char path[288]")[0]
    code = en_host.with_english(code)
    code = code.replace(
        "ui_language_t ui_language(void){return UI_LANG_EN;}",
        "static ui_language_t test_lang = UI_LANG_CN;\nui_language_t ui_language(void){return test_lang;}",
    )
    code += host.function("ui_text_value_box", files_native.KIT) + "\n"
    code += r'''
#include "read_sync.h"
typedef struct { char ssid[33]; int8_t rssi; } wifi_transfer_network_t;
enum { WIFI_TRANSFER_SCAN_MAX = 16, DISPLAY_REFRESH_FEEDBACK = 1, DISPLAY_REFRESH_DEFAULT = 0 };
static const char* app_settings_device_name(void) { return "书房 mogo"; }
static bool usb_storage_active(void) { return false; }
static bool storage_jobs_quiesce(int ms) { (void)ms; return true; }
static bool app_book_flush_for_sync(void) { return true; }
static esp_err_t network_service_scan_sync_hotspots(wifi_transfer_network_t* net, size_t* n) { (void)net; *n = 0; return ESP_OK; }
static bool wifi_transfer_is_sync_ssid(const char* ssid) { (void)ssid; return true; }
bool read_sync_start(bool h, bool a, const char* p) { (void)h; (void)a; (void)p; return true; }
void read_sync_status(rs_status_t* out) { memset(out, 0, sizeof(*out)); }
bool read_sync_choose(const char* ip) { (void)ip; return true; }
void read_sync_confirm(void) {}
void read_sync_scan_presented(void) {}
bool read_sync_pause_for_refresh(unsigned timeout_ms) { (void)timeout_ms; return true; }
void read_sync_resume_after_refresh(void) {}
void read_sync_stop(void) {}
static int update_display_fast_page(void* hl) { (void)hl; return 0; }
static int display_refresh_area(void* hl, int k, EpdRect r, int o) { (void)hl; (void)k; (void)r; (void)o; return 0; }
static void guard_draw_result(void* hl, int e) { (void)hl; (void)e; }
static void ui_clear_rect_fast(uint8_t* fb, EpdRect r) { ui_fill_rect_fast(r, UI_GRAY_WHITE, fb); }
'''
    ui_source = re.sub(r'^#include ".*"\n', '', UI.read_text(), flags=re.M)
    code += ui_source + r'''
static void snap(uint8_t* fb, const char* dir, const char* prefix, const char* name) {
    reading_sync_ui_draw(fb);
    if (!dir) return;
    char path[2048];
    snprintf(path, sizeof(path), "%s/%s-%s.raw", dir, prefix, name);
    save(path, fb);
}
static void render_all_views(uint8_t* fb, const char* dir, const char* prefix) {
    reading_sync_ui_enter();
    snap(fb, dir, prefix, "01-menu-wifi");
    s_hotspot_mode = true;
    snap(fb, dir, prefix, "02-menu-hotspot");
    s_notice = "存储忙或进度未保存，请重试";
    snap(fb, dir, prefix, "03-menu-notice");

    reading_sync_ui_enter();
    s_page = PAGE_HOTSPOTS;
    s_hotspot_scan_pending = true;
    snap(fb, dir, prefix, "04-hotspots-scanning");
    s_hotspot_scan_pending = false;
    s_hotspot_count = 0;
    snap(fb, dir, prefix, "05-hotspots-empty");
    s_hotspot_count = 3;
    strcpy(s_hotspots[0].ssid, "mogo-sync-AB12"); s_hotspots[0].rssi = -52;
    strcpy(s_hotspots[1].ssid, "mogo-sync-CD34"); s_hotspots[1].rssi = -68;
    strcpy(s_hotspots[2].ssid, "mogo-sync-EF56"); s_hotspots[2].rssi = -82;
    snap(fb, dir, prefix, "06-hotspots-list");

    reading_sync_ui_enter();
    s_page = PAGE_SESSION; s_active = true; s_creating = true; s_session_ap = true;
    s_status = (rs_status_t){ .phase = RS_WIFI, .name = "书房 mogo" };
    snap(fb, dir, prefix, "07-wifi-connecting");

    s_session_ap = false;
    s_status = (rs_status_t){ .phase = RS_WAIT, .name = "书房 mogo", .ip = "192.168.1.42" };
    snap(fb, dir, prefix, "08-wait-wifi");

    s_session_ap = true;
    s_status = (rs_status_t){ .phase = RS_WAIT, .name = "书房 mogo", .ip = "192.168.4.1", .ssid = "mogo-sync-AB12" };
    snap(fb, dir, prefix, "09-wait-hotspot");

    s_creating = false; s_session_ap = false;
    s_status = (rs_status_t){ .phase = RS_DISCOVER, .name = "书房 mogo", .ip = "192.168.1.88" };
    snap(fb, dir, prefix, "10-discover-empty");
    s_status.peers_n = 2;
    s_status.peers[0] = (rs_peer_t){ .ip = "192.168.1.42", .name = "客厅阅读器" };
    s_status.peers[1] = (rs_peer_t){ .ip = "192.168.1.95", .name = "卧室的 mogo E4P" };
    snap(fb, dir, prefix, "11-discover-list");

    s_page = PAGE_IP_INPUT; s_input[0] = 0; s_notice = NULL;
    snap(fb, dir, prefix, "12-ip-empty");
    strcpy(s_input, "192.168.1.42");
    snap(fb, dir, prefix, "13-ip-filled");

    s_page = PAGE_SESSION; s_creating = false;
    s_status = (rs_status_t){
        .phase = RS_PAIR,
        .name = "书房 mogo",
        .remote = { .ip = "192.168.1.42", .name = "客厅阅读器" },
    };
    snap(fb, dir, prefix, "14-pair-waiting");

    s_creating = true;
    s_status.phase = RS_CONFIRM;
    snap(fb, dir, prefix, "15-confirm");

    s_status.phase = RS_SCAN;
    s_status.progress = (rs_progress_t){ 0 };
    snap(fb, dir, prefix, "16a-syncing-prepare");
    s_status.progress = (rs_progress_t){
        .stage = RS_STAGE_SCAN, .scanned = 1280, .current_book = "百年孤独（典藏版）",
    };
    snap(fb, dir, prefix, "16b-syncing-scan");
    s_status.progress = (rs_progress_t){
        .stage = RS_STAGE_HASH, .scanned = 1280, .hash_done = 350, .hash_total = 1000,
        .current_book = "三体全集：地球往事·黑暗森林·死神永生（完整修订版）",
    };
    snap(fb, dir, prefix, "16c-syncing-hash");
    s_status.progress = (rs_progress_t){
        .stage = RS_STAGE_MATCH, .scanned = 1280, .hash_done = 1000, .hash_total = 1000,
    };
    snap(fb, dir, prefix, "16d-syncing-match");
    s_status.progress = (rs_progress_t){
        .stage = RS_STAGE_SYNC, .scanned = 1280, .hash_done = 1000, .hash_total = 1000,
        .sync_done = 198, .sync_total = 320, .updated = 45,
        .current_book = "The Hitchhiker's Guide to the Galaxy (Complete Omnibus Edition)",
    };
    snap(fb, dir, prefix, "16e-syncing-progress");
    s_status.progress = (rs_progress_t){
        .stage = RS_STAGE_FINISH, .scanned = 1280, .hash_done = 1000, .hash_total = 1000,
        .sync_done = 320, .sync_total = 320, .updated = 68,
    };
    snap(fb, dir, prefix, "16f-syncing-finish");

    s_status.phase = RS_DONE;
    s_status.counts = (rs_counts_t){ .completed = 12, .total = 12, .updated = 5, .skipped = 3 };
    snap(fb, dir, prefix, "17-done");

    s_status.phase = RS_FAILED;
    s_status.failed_at = RS_CONFIRM;
    s_status.counts = (rs_counts_t){ .completed = 0, .total = 0, .updated = 0, .skipped = 0 };
    snap(fb, dir, prefix, "18-failed-confirm");
}
int main(int argc, char** argv) {
    assert(argc == 2 && ttf_font_open_builtin() == ESP_OK);
    bound_catalog();
    uint8_t* fb = malloc(684 * 1216 / 2);
    assert(fb);
    for (font_percent = 100; font_percent <= 200; font_percent += 20) {
        test_lang = UI_LANG_CN;
        render_all_views(fb, font_percent == 120 ? argv[1] : NULL, "zh-120");
        if (font_percent == 200) render_all_views(fb, argv[1], "zh-200");
        test_lang = UI_LANG_EN;
        render_all_views(fb, font_percent == 120 ? argv[1] : NULL, "en-120");
    }
    free(fb);
    printf("PASS: 18 sync views across 6 font scales in zh-CN & English (%u glyph bounds checks)\n", text_checks);
    return 0;
}
'''
    return code


def run_raster(output):
    files_native.run(output, raster_unit())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    run_logic_tests()
    if args.output:
        run_raster(args.output.resolve())
    else:
        with tempfile.TemporaryDirectory(prefix="read-sync-raster-") as folder:
            run_raster(Path(folder))
