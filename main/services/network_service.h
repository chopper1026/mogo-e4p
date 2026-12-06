/* SPDX-License-Identifier: Apache-2.0
 * External-network route and lease service.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "network_policy.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool cellular_capability_known;
    bool cellular_capable;
    bool cellular_enabled;
    bool cellular_ready;
    int cellular_signal;
    uint8_t cellular_state;
    char cellular_detail[96];
    bool wifi_enabled;
    bool wifi_ready;
    network_route_t route;
    network_auto_priority_t auto_priority;
    network_bearer_t active_bearer;
} network_status_t;

typedef struct {
    network_bearer_t bearer;
    network_use_t use;
    bool owns_wifi;
    bool owns_cellular;
    bool active;
} network_lease_t;

void network_service_init(void);
void network_service_poll(void);
/// 承载静默/恢复与业务准入共用控制门。/ Sleep handoff shares the bearer gate with business admission.
bool network_service_pause_for_sleep(void);
void network_service_resume_after_sleep(void);
void network_service_get_status(network_status_t *out);

/// Toggle one radio and select it as the business route when enabling it.
esp_err_t network_service_set_enabled(network_bearer_t bearer, bool enabled);
esp_err_t network_service_set_route(network_route_t route, network_auto_priority_t priority);
network_route_t network_service_route(void);
network_auto_priority_t network_service_auto_priority(void);

/// 自动任务是否可以自行开射频：开关关闭时只有已联通的承载才算可用。
/// Whether automatic work may raise a radio: with the switch off, only an already connected
/// bearer counts as available.
bool network_service_auto_wifi_allowed(void);

/* ---- 补跑队列 / Catch-up queue ---- */
/// 记录“上次没拿到有效数据”：置位待补跑，拿到有效数据后清位。补跑不受自动开 Wi-Fi 开关约束。
/// Record "no valid data last time": arm the catch-up slot, clear it once valid data arrives.
/// Catch-up ignores the auto Wi-Fi switch because it only runs on a live bearer.
void network_service_catchup_note(network_use_t use, bool pending);
/// 是否还有任一会需要在联网就绪后补跑（关闭方据此延后关闭射频）。
/// Whether any use still needs a catch-up run once a bearer is ready; closers defer on this.
bool network_service_catchup_waiting(void);
/// 现在是否轮到该任务补跑；can_run 为假时不占槽位，避免无人的任务把队列卡住。
/// 同一次联网窗口内每个业务最多补跑 3 次（失败后 2.5→5→10 秒退避），用完就留到下次连上。
/// Whether this use is next in the catch-up queue; a caller that cannot run now never claims it.
/// Each use gets at most three attempts per live-bearer window (backing off 2.5 → 5 → 10 s after
/// failures); once spent it waits for the next connection.
bool network_service_catchup_wants(network_use_t use, bool can_run);
/// 结束一次补跑：got_valid 为真则清位；无论成败都释放槽位并留出下一次的间隔。
/// Finish one catch-up run: clear the flag when valid data arrived, release the slot either way.
void network_service_catchup_finish(network_use_t use, bool got_valid);
/// 请求关闭 Wi-Fi：有补跑任务时延后到队列排空，返回 false 表示已延后，电源仍开着。
/// 延后不等于不关：队列一空（或链路掉了）就真的关射频，没补到的任务留到下一次连上再补。
/// Ask to close Wi-Fi: deferred until the catch-up queue drains; false means it was deferred and
/// the radio stays up. Deferral never means never closing: the radio is stopped as soon as the
/// queue is empty (or the bearer dropped), and unfinished entries wait for the next live bearer.
bool network_service_request_wifi_close(void);

/// Acquire the user-selected bearer. Forced routes fail closed; AUTO follows priority.
esp_err_t network_service_acquire(network_use_t use, network_lease_t *lease);
/// 只借用已经就绪的纯联网 STA；不启动无线、不回退。/ Borrow only a ready network-only STA; no radio start or fallback.
esp_err_t network_service_borrow_ready_wifi(network_lease_t *lease);
bool network_service_wait_ready(network_lease_t *lease, uint32_t timeout_ms);
/// 取消不消费租约；调用者照常释放。/ Cancellation leaves lease ownership with the caller.
bool network_service_wait_ready_cancelable(network_lease_t *lease, uint32_t timeout_ms,
                                           bool (*cancelled)(void));
void network_service_release(network_lease_t *lease);

/// 通过选定承载对时；只有手动请求可临时开启关闭的 4G。/ Sync over the selected bearer; only manual requests may start switched-off cellular.
esp_err_t network_service_sync_time(uint32_t *utc_seconds, bool automatic, bool (*cancelled)(void));
esp_err_t network_service_sync_time_on_lease(network_lease_t *lease, uint32_t *utc_seconds, bool (*cancelled)(void));
/// 调用者先发取消信号，再请求 Wi-Fi 中断并有界等待租约交还。/ Signal cancellation first, then interrupt Wi-Fi sync and wait boundedly for handoff.
void network_service_cancel_time_sync(void);
/// Consume a successful cellular-side sync on the main loop. Wi-Fi keeps its
/// existing pending-event queue for compatibility.
bool network_service_take_time_sync(uint32_t *utc_seconds);

#ifdef __cplusplus
}
#endif
