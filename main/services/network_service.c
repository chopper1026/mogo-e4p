/* SPDX-License-Identifier: Apache-2.0
 *
 * The service is the only owner of the external business bearer decision.
 * Manual Wi-Fi and cellular enable actions are mutually exclusive: enabling
 * one bearer stops the other when it is idle and selects that bearer for
 * business traffic. Wi-Fi transfer remains the owner of its AP/STA server;
 * this layer only borrows its network-only STA path for time, weather and OTA.
 */
#include "network_service.h"

#include <stdatomic.h>
#include <string.h>
#include <time.h>

#include "cellular_service.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "settings.h"
#include "wifi_transfer.h"

static network_route_t s_route = NETWORK_ROUTE_AUTO;
static network_auto_priority_t s_priority = NETWORK_AUTO_WIFI_FIRST;
static atomic_bool s_time_cancel;
static atomic_uint s_cellular_time_pending;
static atomic_bool s_time_active;
static atomic_uint s_wifi_leases;
static atomic_uint s_cellular_leases;
static atomic_bool s_cellular_control;
// 补跑队列：每个业务一个 pending 位，联网就绪上升沿后按 时间→天气→升级 顺序串行补跑，
// 两次之间留 NETWORK_CATCHUP_GAP_US，避免一次性把所有请求打在同一条链路上。
// Catch-up queue: one pending bit per use, drained serially in time → weather → update order
// after a bearer becomes ready, with a gap between runs so one link never takes every request at once.
#define NETWORK_CATCHUP_GAP_US (2500LL * 1000)
// 失败重试上限：同一次联网窗口内每个业务最多补跑这么多次，失败后按 2.5→5→10 秒退避；
// 用完次数就不再尝试，pending 留着等下一次连上（用户 2026-12-03 追问"重试有没有上限"）。
// Per-window retry cap: each use gets at most this many catch-up attempts in one live-bearer
// window, backing off 2.5 → 5 → 10 s after failures. Once spent, the pending flag waits for the
// next connection instead of hammering the link.
#define NETWORK_CATCHUP_ATTEMPTS_PER_WINDOW 3u
#define NETWORK_CATCHUP_USES 3
static bool s_catchup_pending[NETWORK_CATCHUP_USES];
static unsigned s_catchup_attempts[NETWORK_CATCHUP_USES];
static int s_catchup_active = -1;
static int64_t s_catchup_next_us;
static bool s_ready_seen;
// 关闭方在有补跑任务时只能延后：射频要留在原地让补跑跑完。
// Closers may only defer while catch-up is pending: the radio must stay up until the queue drains.
static atomic_bool s_wifi_close_pending;

static bool time_cancelled(void) {
    return atomic_load(&s_time_cancel);
}

static esp_err_t sync_time_cellular(uint32_t *utc_seconds) {
    if (!utc_seconds || time_cancelled()) return ESP_ERR_INVALID_STATE;
    *utc_seconds = 0;
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(3,
        ESP_SNTP_SERVER_LIST("203.107.6.88", "162.159.200.123", "ntp.aliyun.com"));
    esp_err_t err = esp_netif_sntp_init(&config);
    if (err != ESP_OK) return err;
    const int64_t deadline = esp_timer_get_time() + 20000000;
    do {
        if (time_cancelled()) { err = ESP_ERR_INVALID_STATE; break; }
        err = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(100));
    } while (err == ESP_ERR_TIMEOUT && esp_timer_get_time() < deadline);
    if (err == ESP_OK && time_cancelled()) err = ESP_ERR_INVALID_STATE;
    if (err == ESP_OK) {
        time_t now = time(NULL);
        if (now >= 1704067200 && now <= 4102444799U) {
            *utc_seconds = (uint32_t)now;
        } else {
            err = ESP_ERR_INVALID_RESPONSE;
        }
    }
    esp_netif_sntp_deinit();
    return err;
}

esp_err_t network_service_sync_time_on_lease(network_lease_t *lease, uint32_t *utc_seconds) {
    if (!lease || !lease->active || !utc_seconds) return ESP_ERR_INVALID_ARG;
    *utc_seconds = 0;
    if (time_cancelled()) return ESP_ERR_INVALID_STATE;
    if (!network_service_wait_ready(lease, 30000)) return ESP_ERR_TIMEOUT;
    if (lease->bearer == NETWORK_BEARER_WIFI)
        return wifi_transfer_sync_time_online(utc_seconds);
    if (lease->bearer == NETWORK_BEARER_CELLULAR)
        return sync_time_cellular(utc_seconds);
    return ESP_ERR_NOT_FOUND;
}

static network_bearer_t resolve_ready_bearer(const network_status_t *status) {
    if (!status) return NETWORK_BEARER_NONE;
    if (status->route == NETWORK_ROUTE_WIFI)
        return status->wifi_ready ? NETWORK_BEARER_WIFI : NETWORK_BEARER_NONE;
    if (status->route == NETWORK_ROUTE_CELLULAR)
        return status->cellular_ready ? NETWORK_BEARER_CELLULAR : NETWORK_BEARER_NONE;
    if (status->auto_priority == NETWORK_AUTO_CELLULAR_FIRST) {
        if (status->cellular_ready) return NETWORK_BEARER_CELLULAR;
        if (status->wifi_ready) return NETWORK_BEARER_WIFI;
    } else {
        if (status->wifi_ready) return NETWORK_BEARER_WIFI;
        if (status->cellular_ready) return NETWORK_BEARER_CELLULAR;
    }
    return NETWORK_BEARER_NONE;
}

static bool saved_wifi(void) {
    char ssid[33] = {0};
    bool configured = false;
    return wifi_transfer_get_saved_wifi(ssid, &configured) == ESP_OK && configured;
}

static esp_err_t start_wifi_for_lease(network_lease_t *lease) {
    wifi_transfer_status_t status;
    wifi_transfer_get_status(&status);
    if (status.mode == WIFI_TRANSFER_MODE_STA &&
        (status.network_ready || status.state == WIFI_TRANSFER_STARTING)) {
        lease->owns_wifi = false;
        return ESP_OK;
    }
    const bool retry = status.state == WIFI_TRANSFER_ERROR && status.network_only &&
        status.mode == WIFI_TRANSFER_MODE_STA;
    if (status.state != WIFI_TRANSFER_STOPPED && !retry) return ESP_ERR_INVALID_STATE;
    if (!saved_wifi()) return ESP_ERR_NOT_FOUND;
    // 准入与无线切换共用控制门；仅重建没有其他租约的纯联网失败会话。
    // Admission shares the radio-control gate; rebuild failed network-only sessions without other leases.
    if (retry && (atomic_load(&s_wifi_leases) || !wifi_transfer_try_stop_if_idle()))
        return ESP_ERR_INVALID_STATE;
    const wifi_transfer_cfg_t cfg = {.mode = WIFI_TRANSFER_MODE_STA, .network_only = true};
    esp_err_t err = wifi_transfer_start(&cfg);
    if (err == ESP_OK) lease->owns_wifi = true;
    return err;
}

static bool start_cellular_for_lease(const network_status_t *status) {
    if (!status || !status->cellular_capable || !status->cellular_enabled ||
        status->cellular_ready) return false;
    // These states are terminal for the current SIM/registration attempt.
    // AUTO must be allowed to fall through to the other bearer immediately.
    if (status->cellular_state == CELLULAR_SERVICE_NO_SIM ||
        status->cellular_state == CELLULAR_SERVICE_SIM_NOT_READY ||
        status->cellular_state == CELLULAR_SERVICE_NO_REGISTRATION ||
        status->cellular_state == CELLULAR_SERVICE_ERROR) return false;
    return cellular_service_set_enabled(true) == ESP_OK;
}

static bool select_bearer_netif(network_bearer_t bearer) {
    void *netif = bearer == NETWORK_BEARER_CELLULAR ? cellular_service_netif()
        : bearer == NETWORK_BEARER_WIFI ? wifi_transfer_netif() : NULL;
    return netif && esp_netif_set_default_netif((esp_netif_t *)netif) == ESP_OK;
}

static esp_err_t acquire_bearer(network_bearer_t bearer, network_lease_t *lease) {
    if (!lease) return ESP_ERR_INVALID_ARG;
    *lease = (network_lease_t){0};
    bool idle = false;
    if (!atomic_compare_exchange_strong(&s_cellular_control, &idle, true))
        return ESP_ERR_INVALID_STATE;
    network_status_t status;
    network_service_get_status(&status);
    esp_err_t error = ESP_ERR_NOT_FOUND;
    if (bearer == NETWORK_BEARER_WIFI) {
        error = status.wifi_ready ? ESP_OK : start_wifi_for_lease(lease);
        if (error == ESP_OK) {
            lease->bearer = NETWORK_BEARER_WIFI;
            lease->active = true;
        }
    } else if (bearer == NETWORK_BEARER_CELLULAR) {
        if (status.cellular_ready || start_cellular_for_lease(&status)) {
            lease->bearer = NETWORK_BEARER_CELLULAR;
            lease->active = true;
            error = ESP_OK;
        }
    }
    if (lease->active && lease->bearer == NETWORK_BEARER_WIFI) atomic_fetch_add(&s_wifi_leases, 1);
    else if (lease->active) atomic_fetch_add(&s_cellular_leases, 1);
    if ((lease->bearer == NETWORK_BEARER_WIFI && status.wifi_ready) ||
        (lease->bearer == NETWORK_BEARER_CELLULAR && status.cellular_ready))
        (void)select_bearer_netif(lease->bearer);
    atomic_store(&s_cellular_control, false);
    return error;
}

void network_service_init(void) {
    s_route = (network_route_t)app_settings_network_route();
    s_priority = (network_auto_priority_t)app_settings_network_auto_priority();
    if (!network_route_valid(s_route)) s_route = NETWORK_ROUTE_AUTO;
    if (!network_auto_priority_valid(s_priority)) s_priority = NETWORK_AUTO_WIFI_FIRST;
    atomic_store(&s_time_cancel, false);
    atomic_store(&s_cellular_time_pending, 0);
    atomic_store(&s_time_active, false);
    atomic_store(&s_wifi_leases, 0);
    atomic_store(&s_cellular_leases, 0);
    atomic_store(&s_cellular_control, false);
    memset(s_catchup_pending, 0, sizeof(s_catchup_pending));
    memset(s_catchup_attempts, 0, sizeof(s_catchup_attempts));
    s_catchup_active = -1;
    s_catchup_next_us = 0;
    s_ready_seen = false;
    atomic_store(&s_wifi_close_pending, false);
}

static bool catchup_any(void) {
    for (int i = 0; i < NETWORK_CATCHUP_USES; ++i)
        if (s_catchup_pending[i]) return true;
    return false;
}

// 就绪上升沿开一轮补跑窗口；链路掉线立即收窗，未补到的任务留到下一次连上。
// A ready edge opens one catch-up window; losing the bearer closes it and keeps the rest pending.
static void network_catchup_poll_ready(bool ready) {
    const int64_t now = esp_timer_get_time();
    if (ready && !s_ready_seen) {
        s_catchup_active = -1;
        // 新窗口重新给满重试次数：上限按"每次连上"计，不跨连接累计。
        // A new window refills the retry budget: the cap is per connection, never accumulated.
        memset(s_catchup_attempts, 0, sizeof(s_catchup_attempts));
        s_catchup_next_us = now + 1000000;
    } else if (!ready) {
        s_catchup_active = -1;
    }
    s_ready_seen = ready;
    if (!atomic_load(&s_wifi_close_pending)) return;
    // 延后只在补跑进行期间成立：队列排空或链路掉了就真的关射频，未补到的任务留到下次连上。
    // The deferral only lasts while catch-up is pending: once the queue drains (or the bearer
    // drops) the radio is closed and unfinished entries wait for the next live bearer.
    if ((!ready || !catchup_any()) && !atomic_load(&s_wifi_leases)) {
        if (wifi_transfer_try_stop_if_idle()) {
            atomic_store(&s_wifi_close_pending, false);
            ESP_LOGI("network", "deferred wifi close completed after catch-up");
        }
    }
}

void network_service_catchup_note(network_use_t use, bool pending) {
    if (use < NETWORK_USE_TIME || use >= NETWORK_CATCHUP_USES) return;
    if (s_catchup_pending[use] == pending) return;
    s_catchup_pending[use] = pending;
    ESP_LOGI("network", "catch-up %s %s", use == NETWORK_USE_TIME ? "time" :
             use == NETWORK_USE_WEATHER ? "weather" : "update", pending ? "pending" : "done");
    // 新置位的任务排到当前等待之后，不再抢占正在补跑的那一项。
    // A newly armed use queues behind the current one instead of preempting it.
    if (pending && s_catchup_active < 0) s_catchup_next_us = esp_timer_get_time() + NETWORK_CATCHUP_GAP_US;
}

bool network_service_catchup_waiting(void) { return catchup_any(); }

bool network_service_catchup_wants(network_use_t use, bool can_run) {
    if (!can_run || use < NETWORK_USE_TIME || use >= NETWORK_CATCHUP_USES) return false;
    if (!s_ready_seen || !s_catchup_pending[use]) return false;
    // 本窗口的重试次数用完了：不再拉起，等下一次连上的新窗口。
    // The per-window retry budget is spent: wait for the next window instead of retrying again.
    if (s_catchup_attempts[use] >= NETWORK_CATCHUP_ATTEMPTS_PER_WINDOW) return false;
    if (s_catchup_active >= 0) return s_catchup_active == (int)use;
    if (esp_timer_get_time() < s_catchup_next_us) return false;
    // 固定顺序扫描，保证任务多的日子也是 时间→天气→升级 的次序，不按谁先轮询到。
    // Scan in fixed order so the sequence stays time → weather → update, not poll order.
    for (int i = 0; i < NETWORK_CATCHUP_USES; ++i) {
        if (!s_catchup_pending[i]) continue;
        s_catchup_active = i;
        return i == (int)use;
    }
    return false;
}

void network_service_catchup_finish(network_use_t use, bool got_valid) {
    if (use < NETWORK_USE_TIME || use >= NETWORK_CATCHUP_USES) return;
    const int64_t now = esp_timer_get_time();
    if (got_valid) {
        s_catchup_pending[use] = false;
        s_catchup_attempts[use] = 0;
    } else {
        // 失败：记一次尝试并按 2.5 → 5 → 10 秒退避；用完 NETWORK_CATCHUP_ATTEMPTS_PER_WINDOW
        // 就不再拉起，pending 留到下一次连上。
        // Failure: count the attempt and back off 2.5 → 5 → 10 s; once the per-window budget is
        // spent nothing more is raised and the pending flag waits for the next connection.
        if (s_catchup_attempts[use] < NETWORK_CATCHUP_ATTEMPTS_PER_WINDOW) ++s_catchup_attempts[use];
        if (s_catchup_attempts[use] >= NETWORK_CATCHUP_ATTEMPTS_PER_WINDOW)
            ESP_LOGW("network", "catch-up %s gave up for this connection (%u attempts)", use == NETWORK_USE_TIME ? "time" :
                     use == NETWORK_USE_WEATHER ? "weather" : "update", s_catchup_attempts[use]);
    }
    s_catchup_active = -1;
    const unsigned shift = s_catchup_attempts[use] > 3 ? 3 : s_catchup_attempts[use];
    s_catchup_next_us = now + (NETWORK_CATCHUP_GAP_US << shift);
}

bool network_service_request_wifi_close(void) {
    if (catchup_any()) {
        // 有补跑任务：记下关闭请求，等队列排空后由 poll() 真正关射频；重复请求不改变这个结论。
        // Catch-up is pending: remember the close request; poll() stops the radio once the queue
        // drains. Repeated requests do not change that outcome.
        atomic_store(&s_wifi_close_pending, true);
        ESP_LOGI("network", "wifi close deferred for catch-up");
        return false;
    }
    atomic_store(&s_wifi_close_pending, false);
    return wifi_transfer_try_stop_if_idle();
}

void network_service_poll(void) {
    cellular_service_poll();
    network_status_t status;
    network_service_get_status(&status);
    // A recovered preferred radio must not replace an in-flight business route.
    network_bearer_t bearer = status.active_bearer;
    if (atomic_load(&s_cellular_leases))
        bearer = status.cellular_ready ? NETWORK_BEARER_CELLULAR : NETWORK_BEARER_NONE;
    else if (atomic_load(&s_wifi_leases))
        bearer = status.wifi_ready ? NETWORK_BEARER_WIFI : NETWORK_BEARER_NONE;
    (void)select_bearer_netif(bearer);
    network_catchup_poll_ready(status.wifi_ready || status.cellular_ready);
}

void network_service_get_status(network_status_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    wifi_transfer_status_t wifi = {0};
    cellular_service_status_t cellular = {0};
    wifi_transfer_get_status(&wifi);
    cellular_service_get_status(&cellular);
    out->cellular_capability_known = cellular.capability_known;
    out->cellular_capable = cellular.capable;
    out->cellular_enabled = cellular.enabled;
    out->cellular_ready = cellular.ready;
    out->cellular_signal = cellular.signal_strength;
    out->cellular_state = (uint8_t)cellular.state;
    memcpy(out->cellular_detail, cellular.detail, sizeof(out->cellular_detail));
    out->cellular_detail[sizeof(out->cellular_detail) - 1] = '\0';
    out->wifi_enabled = wifi.state != WIFI_TRANSFER_STOPPED;
    out->wifi_ready = wifi.mode == WIFI_TRANSFER_MODE_STA && wifi.network_ready;
    out->route = s_route;
    out->auto_priority = s_priority;
    out->active_bearer = resolve_ready_bearer(out);
}

bool network_service_auto_wifi_allowed(void) {
    if (app_settings_auto_wifi()) return true;
    network_status_t status;
    network_service_get_status(&status);
    return status.wifi_ready || status.cellular_ready;
}

esp_err_t network_service_set_enabled(network_bearer_t bearer, bool enabled) {
    if (bearer != NETWORK_BEARER_WIFI && bearer != NETWORK_BEARER_CELLULAR)
        return ESP_ERR_INVALID_ARG;
    bool idle = false;
    if (!atomic_compare_exchange_strong(&s_cellular_control, &idle, true))
        return ESP_ERR_INVALID_STATE;

    esp_err_t err = ESP_OK;
    if (!enabled) {
        if (bearer == NETWORK_BEARER_CELLULAR) {
            err = atomic_load(&s_cellular_leases) != 0
                ? ESP_ERR_INVALID_STATE : cellular_service_set_enabled(false);
        } else if (atomic_load(&s_wifi_leases) != 0) {
            err = ESP_ERR_INVALID_STATE;
        } else if (!network_service_request_wifi_close()) {
            // 有补跑任务：先记下关闭请求，由 poll() 在队列排空后真正关射频。
            // Catch-up is pending: remember the request and let poll() stop the radio afterwards.
            err = ESP_OK;
        } else {
            err = ESP_OK;
        }
        atomic_store(&s_cellular_control, false);
        return err;
    }

    if (bearer == NETWORK_BEARER_CELLULAR) {
        // A live Wi-Fi business lease cannot be interrupted by a manual 4G switch.
        if (atomic_load(&s_wifi_leases) != 0) err = ESP_ERR_INVALID_STATE;
        if (err == ESP_OK) {
            wifi_transfer_status_t wifi = {0};
            wifi_transfer_get_status(&wifi);
            const bool wifi_was_enabled = wifi.state != WIFI_TRANSFER_STOPPED;
            if (wifi_was_enabled && !wifi_transfer_try_stop_if_idle()) err = ESP_ERR_INVALID_STATE;
            if (err == ESP_OK) err = cellular_service_set_enabled(true);
        }
        if (err == ESP_OK) {
            s_route = NETWORK_ROUTE_CELLULAR;
            app_settings_set_network_route(s_route);
        }
        atomic_store(&s_cellular_control, false);
        return err;
    }

    // A live cellular business lease cannot be interrupted by a manual Wi-Fi switch.
    if (atomic_load(&s_cellular_leases) != 0) err = ESP_ERR_INVALID_STATE;
    cellular_service_status_t cellular = {0};
    cellular_service_get_status(&cellular);
    const bool cellular_was_enabled = cellular.enabled;
    if (err == ESP_OK && !saved_wifi()) err = ESP_ERR_NOT_FOUND;
    if (err == ESP_OK && cellular_was_enabled) err = cellular_service_set_enabled(false);
    if (err == ESP_OK) {
        network_lease_t connection = {0};
        err = start_wifi_for_lease(&connection);
    }
    if (err != ESP_OK && cellular_was_enabled) (void)cellular_service_set_enabled(true);
    if (err == ESP_OK) {
        s_route = NETWORK_ROUTE_WIFI;
        app_settings_set_network_route(s_route);
    }
    atomic_store(&s_cellular_control, false);
    return err;
}

esp_err_t network_service_prepare_wifi(void) {
    bool idle = false;
    if (!atomic_compare_exchange_strong(&s_cellular_control, &idle, true))
        return ESP_ERR_INVALID_STATE;
    const esp_err_t err = atomic_load(&s_cellular_leases) != 0
        ? ESP_ERR_INVALID_STATE : cellular_service_set_enabled(false);
    atomic_store(&s_cellular_control, false);
    return err;
}

esp_err_t network_service_set_route(network_route_t route, network_auto_priority_t priority) {
    if (!network_route_valid(route) || !network_auto_priority_valid(priority)) return ESP_ERR_INVALID_ARG;
    cellular_service_status_t cellular = {0};
    cellular_service_get_status(&cellular);
    if (route == NETWORK_ROUTE_CELLULAR && cellular.capability_known && !cellular.capable)
        return ESP_ERR_NOT_SUPPORTED;
    s_route = route;
    s_priority = priority;
    app_settings_set_network_route(route);
    app_settings_set_network_auto_priority(priority);
    return ESP_OK;
}

network_route_t network_service_route(void) { return s_route; }
network_auto_priority_t network_service_auto_priority(void) { return s_priority; }

esp_err_t network_service_acquire(network_use_t use, network_lease_t *lease) {
    (void)use;
    if (!lease) return ESP_ERR_INVALID_ARG;
    *lease = (network_lease_t){0};
    network_status_t status;
    network_service_get_status(&status);
    network_bearer_t first = resolve_ready_bearer(&status);
    if (first == NETWORK_BEARER_NONE) {
        first = status.route == NETWORK_ROUTE_CELLULAR ||
            (status.route == NETWORK_ROUTE_AUTO && status.auto_priority == NETWORK_AUTO_CELLULAR_FIRST)
            ? NETWORK_BEARER_CELLULAR : NETWORK_BEARER_WIFI;
    }
    esp_err_t err = acquire_bearer(first, lease);
    if (err == ESP_OK || status.route != NETWORK_ROUTE_AUTO) return err;
    esp_err_t fallback_error = acquire_bearer(first == NETWORK_BEARER_WIFI
        ? NETWORK_BEARER_CELLULAR : NETWORK_BEARER_WIFI, lease);
    // 回退承载不存在时保留首选承载的真实启动错误。/ Keep the first startup error if the fallback is absent.
    return fallback_error == ESP_ERR_NOT_FOUND ? err : fallback_error;
}

bool network_service_wait_ready(network_lease_t *lease, uint32_t timeout_ms) {
    if (!lease || !lease->active) return false;
    const int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    for (unsigned attempt = 0; attempt < 2 && lease->active; ++attempt) {
        bool failed = false;
        while (esp_timer_get_time() < deadline) {
            network_service_poll();
            network_status_t status;
            network_service_get_status(&status);
            if ((lease->bearer == NETWORK_BEARER_WIFI && status.wifi_ready) ||
                (lease->bearer == NETWORK_BEARER_CELLULAR && status.cellular_ready)) {
                // Readiness can change between poll() and the snapshot above.
                // Establish the lease's route before any DNS/TCP/TLS operation.
                if (select_bearer_netif(lease->bearer)) return true;
            }
            if (lease->bearer == NETWORK_BEARER_CELLULAR &&
                (status.cellular_state == CELLULAR_SERVICE_NO_SIM ||
                 status.cellular_state == CELLULAR_SERVICE_SIM_NOT_READY ||
                 status.cellular_state == CELLULAR_SERVICE_NO_REGISTRATION ||
                 status.cellular_state == CELLULAR_SERVICE_ERROR ||
                 (status.cellular_state == CELLULAR_SERVICE_STOPPED &&
                  status.cellular_capability_known))) {
                failed = true;
                break;
            }
            wifi_transfer_status_t wifi = {0};
            wifi_transfer_get_status(&wifi);
            if (lease->bearer == NETWORK_BEARER_WIFI && wifi.state == WIFI_TRANSFER_ERROR) {
                failed = true;
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        if (!failed && esp_timer_get_time() >= deadline) break;
        // AUTO may use the other bearer after a terminal registration or
        // connection error. Forced routes intentionally fail closed.
        if (s_route != NETWORK_ROUTE_AUTO || attempt != 0) break;
        const network_bearer_t fallback = lease->bearer == NETWORK_BEARER_WIFI
            ? NETWORK_BEARER_CELLULAR : NETWORK_BEARER_WIFI;
        network_service_release(lease);
        network_lease_t replacement;
        if (acquire_bearer(fallback, &replacement) != ESP_OK) break;
        *lease = replacement;
    }
    return false;
}

void network_service_release(network_lease_t *lease) {
    if (!lease || !lease->active) return;
    if (lease->owns_wifi) wifi_transfer_stop();
    if (lease->bearer == NETWORK_BEARER_WIFI) atomic_fetch_sub(&s_wifi_leases, 1);
    else if (lease->bearer == NETWORK_BEARER_CELLULAR) atomic_fetch_sub(&s_cellular_leases, 1);
    *lease = (network_lease_t){0};
}

esp_err_t network_service_sync_time(uint32_t *utc_seconds, bool automatic) {
    if (!utc_seconds) return ESP_ERR_INVALID_ARG;
    *utc_seconds = 0;
    if (!automatic) network_service_cancel_time_sync();
    bool expected = false;
    if (!atomic_compare_exchange_strong(&s_time_active, &expected, true)) return ESP_ERR_INVALID_STATE;
    atomic_store(&s_time_cancel, false);
    network_lease_t lease;
    esp_err_t err = network_service_acquire(NETWORK_USE_TIME, &lease);
    if (err != ESP_OK) {
        atomic_store(&s_time_active, false);
        return err;
    }
    err = network_service_sync_time_on_lease(&lease, utc_seconds);
    if (err == ESP_OK && lease.bearer == NETWORK_BEARER_CELLULAR)
        atomic_store(&s_cellular_time_pending, *utc_seconds);
    network_service_release(&lease);
    atomic_store(&s_time_active, false);
    return err;
}

void network_service_cancel_time_sync(void) {
    atomic_store(&s_time_cancel, true);
    (void)wifi_transfer_cancel_time_sync();
    const int64_t deadline = esp_timer_get_time() + 2000000;
    while (atomic_load(&s_time_active) && esp_timer_get_time() < deadline)
        vTaskDelay(pdMS_TO_TICKS(10));
}

bool network_service_take_time_sync(uint32_t *utc_seconds) {
    if (!utc_seconds) return false;
    if (wifi_transfer_take_time_sync(utc_seconds)) return true;
    uint32_t pending = atomic_exchange(&s_cellular_time_pending, 0);
    *utc_seconds = pending;
    return pending != 0;
}
