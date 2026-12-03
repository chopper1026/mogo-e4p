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
    bool owns_wifi;
    bool owns_cellular;
    bool active;
} network_lease_t;

void network_service_init(void);
void network_service_poll(void);
void network_service_get_status(network_status_t *out);

/// Toggle one radio and select it as the business route when enabling it.
esp_err_t network_service_set_enabled(network_bearer_t bearer, bool enabled);
/// Stop cellular before a local Wi-Fi AP/STA transfer without changing the business route.
esp_err_t network_service_prepare_wifi(void);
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
/// Whether this use is next in the catch-up queue; a caller that cannot run now never claims it.
bool network_service_catchup_wants(network_use_t use, bool can_run);
/// 结束一次补跑：got_valid 为真则清位；无论成败都释放槽位并留出下一次的间隔。
/// Finish one catch-up run: clear the flag when valid data arrived, release the slot either way.
void network_service_catchup_finish(network_use_t use, bool got_valid);
/// 请求关闭 Wi-Fi：有补跑任务时延后到补跑结束，返回 false 表示已延后。
/// 延后不等于不关：最多等 30 秒，且每完成一次补跑就重置这个窗口；窗口到期仍会关射频，
/// 没跑完的任务留到下一次连上再补。
/// Ask to close Wi-Fi: deferred while catch-up is pending; false means it was deferred.
/// Deferral never means never closing: the wait is capped at 30 s and reset after every finished
/// run; on expiry the radio closes anyway and unfinished entries wait for the next live bearer.
bool network_service_request_wifi_close(void);

/// Acquire the user-selected bearer. Forced routes fail closed; AUTO follows priority.
esp_err_t network_service_acquire(network_use_t use, network_lease_t *lease);
bool network_service_wait_ready(network_lease_t *lease, uint32_t timeout_ms);
void network_service_release(network_lease_t *lease);

/// Synchronize time through the selected external bearer. The automatic form
/// remains cancellable by the existing time-service cancellation path.
esp_err_t network_service_sync_time(uint32_t *utc_seconds, bool automatic);
esp_err_t network_service_sync_time_on_lease(network_lease_t *lease, uint32_t *utc_seconds);
void network_service_cancel_time_sync(void);
/// Consume a successful cellular-side sync on the main loop. Wi-Fi keeps its
/// existing pending-event queue for compatibility.
bool network_service_take_time_sync(uint32_t *utc_seconds);

#ifdef __cplusplus
}
#endif
