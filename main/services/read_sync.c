#include "read_sync.h"
#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "network_local_wifi.h"
#include "network_service.h"
#include "settings.h"

#define PORT 37649
#define DISC "MOGO-RS2?"
#define OFFER "MOGO-RS2!"
#define OFFER_SIZE (sizeof(OFFER) + RS_DEVICE_NAME_CAP)
#define FINISH_TIMEOUT_MS 8000
#define FIN_DRAIN_MS 1000
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static rs_status_t status;
static atomic_bool running, stop, confirmed, scan_presented;
static atomic_bool exchange_active, refresh_pause_req, worker_paused;
static bool host, ap;
static char ssid[33], device_name[RS_DEVICE_NAME_CAP];
static uint32_t peer;
static uint32_t local, mask;
static int64_t deadline, io_until;
static int64_t now(void) {
    return esp_timer_get_time() / 1000;
}
static bool cancelled(void) {
    return atomic_load(&stop);
}
static void phase(rs_phase_t p) {
    portENTER_CRITICAL(&lock);
    status.phase = p;
    portEXIT_CRITICAL(&lock);
}
static void report(rs_counts_t s) {
    portENTER_CRITICAL(&lock);
    status.counts = s;
    portEXIT_CRITICAL(&lock);
}
static void report_progress(const rs_progress_t* p) {
    portENTER_CRITICAL(&lock);
    status.progress = *p;
    portEXIT_CRITICAL(&lock);
}
static void pause_checkpoint(void) {
    if (!atomic_load_explicit(&refresh_pause_req, memory_order_relaxed)) return;
    atomic_store_explicit(&worker_paused, true, memory_order_release);
    while (atomic_load_explicit(&refresh_pause_req, memory_order_acquire) && !cancelled())
        vTaskDelay(pdMS_TO_TICKS(5));
    atomic_store_explicit(&worker_paused, false, memory_order_release);
}
void read_sync_status(rs_status_t* s) {
    portENTER_CRITICAL(&lock);
    *s = status;
    portEXIT_CRITICAL(&lock);
}
static bool wait_for_scan_screen(void) {
    // 点阵推屏在前台同步完成；等待有上限，页面退出时可立即取消。
    // Foreground presentation is synchronous; the wait is bounded and cancellable on page exit.
    const int64_t until = now() + 10000;
    phase(RS_SCAN);
    while (!cancelled() && !atomic_load(&scan_presented) && now() < until)
        vTaskDelay(pdMS_TO_TICKS(20));
    return !cancelled() && atomic_load(&scan_presented);
}
static bool begin_exchange(rs_link_t* link) {
    // 创建方先推屏再发同意；加入方收到同意后推屏，再发原有协议的版本帧。
    // Host presents before sending consent; the joiner presents after consent, before sending the existing version frame.
    if (host && !wait_for_scan_screen()) return false;
    uint8_t yes = 1;
    if (!rs_message(link, &yes, 1, host) || yes != 1) return false;
    return host || wait_for_scan_screen();
}
static bool local_peer(uint32_t ip) {
    return ip && ip != local && (ip & mask) == (local & mask) && (ip | mask) != UINT32_MAX &&
           (ip & ~mask);
}
static struct sockaddr_in addr(uint32_t ip, int port) {
    return (struct sockaddr_in){ .sin_family = AF_INET,
                                 .sin_addr.s_addr = ip,
                                 .sin_port = htons(port) };
}
static int sock(int type, uint32_t ip, int port) {
    int fd = socket(AF_INET, type, 0);
    if (fd < 0) return -1;
    struct sockaddr_in a = addr(ip, port);
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (type == SOCK_DGRAM) setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof(one));
    if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0 || bind(fd, (void*)&a, sizeof(a))) {
        close(fd);
        return -1;
    }
    return fd;
}
static int ready(int fd, bool write) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval t = { .tv_usec = 50000 };
    return select(fd + 1, write ? NULL : &set, write ? &set : NULL, NULL, &t);
}
static bool io(int fd, void* buf, size_t n, bool write) {
    int64_t until = now() + 120000;
    if (io_until) until = io_until;
    uint8_t* p = buf;
    while (n && !cancelled() && now() < until) {
        if (atomic_load_explicit(&exchange_active, memory_order_relaxed)) pause_checkpoint();
        if (cancelled()) return false;
        int r = ready(fd, write);
        if (r < 0) return false;
        if (!r) continue;
        if (atomic_load_explicit(&exchange_active, memory_order_relaxed)) pause_checkpoint();
        if (cancelled()) return false;
        int k = write ? send(fd, p, n, 0) : recv(fd, p, n, 0);
        if (k < 0 && (errno == EWOULDBLOCK || errno == EAGAIN)) continue;
        if (k <= 0) return false;
        n -= k;
        p += k;
    }
    return !n;
}
static bool wait_for_peer_fin(int fd, int64_t until) {
    while (!cancelled() && now() < until) {
        int r = ready(fd, false);
        if (r < 0) return false;
        if (!r) continue;
        uint8_t unexpected;
        int n = recv(fd, &unexpected, sizeof(unexpected), 0);
        if (n < 0 && (errno == EWOULDBLOCK || errno == EAGAIN)) continue;
        return n == 0;
    }
    return false;
}
static bool finish_exchange(rs_link_t* link) {
    io_until = now() + FINISH_TIMEOUT_MS;
    if (!rs_exchange_finish(link, host) || cancelled()) return false;
    // 创建方收到加入方的 FIN 才能退出；这个 FIN 只在加入方收到最终确认后发出。
    // The host may exit only after the joiner's FIN, which follows receipt of the final confirmation.
    if (host) return wait_for_peer_fin(link->fd, io_until);
    if (shutdown(link->fd, SHUT_WR) != 0) return false;
    // 短暂保持 STA，让自己的 FIN 有机会发出。热点关闭时最后的反向 FIN 可能丢失，不撤销已确认的结果。
    // Briefly keep STA up to flush its FIN. An AP going down can lose the reverse FIN, not undo confirmed results.
    (void)wait_for_peer_fin(link->fd, now() + FIN_DRAIN_MS);
    return !cancelled();
}
// 拒绝超长、无效 UTF-8、控制符与可重排设备地址的方向控制符。
// Reject oversized or invalid UTF-8, controls and bidi controls that could reorder the address.
static bool valid_name(const char* name) {
    size_t n = strnlen(name, RS_DEVICE_NAME_CAP);
    if (!n || n == RS_DEVICE_NAME_CAP) return false;
    for (size_t i = 0; i < n;) {
        unsigned c = (unsigned char)name[i++], more;
        uint32_t cp;
        if (c < 0x20 || c == 0x7f) return false;
        if (c < 0x80) continue;
        if (c >= 0xc2 && c <= 0xdf) { cp = c & 31; more = 1; }
        else if (c >= 0xe0 && c <= 0xef) { cp = c & 15; more = 2; }
        else if (c >= 0xf0 && c <= 0xf4) { cp = c & 7; more = 3; }
        else return false;
        unsigned width = more;
        while (more--) {
            if (i == n || ((unsigned char)name[i] & 0xc0) != 0x80) return false;
            cp = (cp << 6) | ((unsigned char)name[i++] & 63);
        }
        if ((width == 2 && cp < 0x800) || (width == 3 && cp < 0x10000) ||
            (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff || (cp >= 0x80 && cp <= 0x9f) ||
            cp == 0x061c || cp == 0x200e || cp == 0x200f || (cp >= 0x2028 && cp <= 0x202e) ||
            (cp >= 0x2066 && cp <= 0x2069))
            return false;
    }
    return true;
}
static bool valid_offer(const char* buf, int n) {
    return n == (int)OFFER_SIZE && !memcmp(buf, OFFER, sizeof(OFFER)) && valid_name(buf + sizeof(OFFER));
}
static void found(uint32_t ip, const char* name) {
    rs_peer_t entry = { 0 };
    if (!inet_ntop(AF_INET, &ip, entry.ip, sizeof(entry.ip))) return;
    strcpy(entry.name, name);
    portENTER_CRITICAL(&lock);
    unsigned i = 0;
    while (i < status.peers_n && strcmp(status.peers[i].ip, entry.ip)) i++;
    if (i == status.peers_n && i < RS_PEER_MAX) status.peers[status.peers_n++] = entry;
    portEXIT_CRITICAL(&lock);
}
static int connect_peer(uint32_t ip) {
    int fd = sock(SOCK_STREAM, local, 0);
    if (fd < 0) return -1;
    struct sockaddr_in a = addr(ip, PORT);
    if (!connect(fd, (void*)&a, sizeof(a))) return fd;
    if (errno == EINPROGRESS) {
        const int64_t until = now() + 8000;
        while (!cancelled() && now() < until) {
            int r = ready(fd, true);
            if (r < 0) break;
            if (!r) continue;
            int err = 0;
            socklen_t len = sizeof(err);
            if (!getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) && !err) return fd;
            break;
        }
    }
    close(fd);
    return -1;
}
static int select_peer(uint32_t* remote_ip) {
    int tcp = -1, udp = -1, fd = -1;
    int64_t broadcast = 0;
    struct sockaddr_in target = addr(local | ~mask, PORT);
    char buf[OFFER_SIZE + 1], offer[OFFER_SIZE] = OFFER;
    if (host) {
        tcp = sock(SOCK_STREAM, local, PORT);
        if (tcp < 0 || listen(tcp, 1)) goto end;
        memcpy(offer + sizeof(OFFER), device_name, sizeof(device_name));
    }
    if (!ap) {
        udp = sock(SOCK_DGRAM, host ? INADDR_ANY : local, host ? PORT : 0);
        if (udp < 0) goto end;
    }
    phase(host ? RS_WAIT : RS_DISCOVER);
    deadline = now() + 180000;
    while (!cancelled() && now() < deadline) {
        struct sockaddr_in from = { 0 };
        socklen_t len = sizeof(from);
        if (host) {
            fd = accept(tcp, (void*)&from, &len);
            if (fd >= 0) {
                if (local_peer(from.sin_addr.s_addr) && fcntl(fd, F_SETFL, O_NONBLOCK) == 0) {
                    *remote_ip = from.sin_addr.s_addr;
                    break;
                }
                close(fd);
                fd = -1;
            }
        } else {
            portENTER_CRITICAL(&lock);
            uint32_t chosen = peer;
            portEXIT_CRITICAL(&lock);
            if (chosen) {
                *remote_ip = chosen;
                phase(RS_PAIR);
                fd = connect_peer(chosen);
                break;
            }
            if (now() >= broadcast) {
                sendto(udp, DISC, sizeof(DISC), 0, (void*)&target, sizeof(target));
                broadcast = now() + 1000;
            }
        }
        if (udp >= 0) {
            len = sizeof(from);
            int k = recvfrom(udp, buf, sizeof(buf), 0, (void*)&from, &len);
            if (k > 0 && local_peer(from.sin_addr.s_addr)) {
                if (host && k == (int)sizeof(DISC) && !memcmp(buf, DISC, sizeof(DISC)))
                    sendto(udp, offer, sizeof(offer), 0, (void*)&from, sizeof(from));
                if (!host && from.sin_port == htons(PORT) && valid_offer(buf, k))
                    found(from.sin_addr.s_addr, buf + sizeof(OFFER));
            }
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
end:
    if (tcp >= 0) close(tcp);
    if (udp >= 0) close(udp);
    return fd;
}
static int connect_session_peer(uint32_t gateway, uint32_t* remote_ip) {
    if (host || !ap) return select_peer(remote_ip);
    // 所选热点的网关就是创建方，不再要求选择 IP。/ The selected hotspot's gateway is the host; skip IP selection.
    if (!local_peer(gateway)) return -1;
    *remote_ip = gateway;
    phase(RS_PAIR);
    return connect_peer(gateway);
}
static bool exchange_names(rs_link_t* link, uint32_t remote_ip) {
    rs_peer_t remote = { 0 };
    if ((!host && !rs_message(link, device_name, sizeof(device_name), true)) ||
        !rs_message(link, remote.name, sizeof(remote.name), false) || !valid_name(remote.name) ||
        (host && !rs_message(link, device_name, sizeof(device_name), true)) ||
        !inet_ntop(AF_INET, &remote_ip, remote.ip, sizeof(remote.ip)))
        return false;
    portENTER_CRITICAL(&lock);
    status.remote = remote;
    portEXIT_CRITICAL(&lock);
    return true;
}
static void worker(void* arg) {
    (void)arg;
    uint32_t owned = 0;
    network_lease_t lease = { 0 };
    rs_link_t link = { .fd = -1, .io = io };
    bool ok = false;
    wifi_transfer_cfg_t cfg = { .mode = host && ap ? WIFI_TRANSFER_MODE_AP : WIFI_TRANSFER_MODE_STA,
                                .network_only = true,
                                .sync_only = true };
    strcpy(cfg.peer_ssid, ssid);
    if (cancelled()) goto end;
    if (ap || network_service_borrow_ready_wifi(&lease) != ESP_OK) {
        if (network_service_start_local_wifi(&cfg, &owned) != ESP_OK) goto end;
    }
    deadline = now() + 30000;
    wifi_transfer_status_t net;
    for (;;) {
        wifi_transfer_get_status(&net);
        if (cancelled() || now() >= deadline || net.state == WIFI_TRANSFER_ERROR) goto end;
        if (net.network_ready) break;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    esp_netif_ip_info_t info;
    if (esp_netif_get_ip_info(wifi_transfer_netif(), &info) != ESP_OK || !info.ip.addr ||
        !info.netmask.addr)
        goto end;
    local = info.ip.addr;
    mask = info.netmask.addr;
    char ip[16];
    if (!inet_ntop(AF_INET, &local, ip, sizeof(ip))) goto end;
    portENTER_CRITICAL(&lock);
    if (host && ap) strcpy(status.ssid, net.ssid);
    strcpy(status.ip, ip);
    portEXIT_CRITICAL(&lock);
    uint32_t remote_ip = 0;
    link.fd = connect_session_peer(info.gw.addr, &remote_ip);
    if (link.fd < 0 || cancelled()) goto end;
    phase(RS_PAIR);
    io_until = now() + 10000;
    if (!rs_pair(&link, host) || !exchange_names(&link, remote_ip)) goto end;
    io_until = 0;
    if (host) {
        phase(RS_CONFIRM);
        deadline = now() + 60000;
        while (!atomic_load(&confirmed) && !cancelled() && now() < deadline)
            vTaskDelay(pdMS_TO_TICKS(50));
        if (!atomic_load(&confirmed) || cancelled()) goto end;
    }
    if (!begin_exchange(&link)) goto end;
    const rs_exchange_hooks_t hooks = {
        .counts = report,
        .progress = report_progress,
        .pause_point = pause_checkpoint,
    };
    atomic_store_explicit(&exchange_active, true, memory_order_release);
    bool exchanged = rs_exchange(&link, host, cancelled, &hooks);
    atomic_store_explicit(&exchange_active, false, memory_order_release);
    if (!exchanged) goto end;
    ok = finish_exchange(&link);
end:
    atomic_store_explicit(&exchange_active, false, memory_order_release);
    atomic_store_explicit(&worker_paused, false, memory_order_release);
    rs_link_close(&link);
    if (link.fd >= 0) close(link.fd);
    if (lease.active) network_service_release(&lease);
    if (owned && !network_service_stop_owned_wifi(owned, false))
        network_service_drop_owned_wifi(owned, false);
    portENTER_CRITICAL(&lock);
    if (!ok) {
        // 加入方握手成功却没收到同意，与握手失败分开提示。
        // Distinguish missing host consent from a failed handshake on the joiner.
        status.failed_at = !host && status.phase == RS_PAIR && status.remote.ip[0] ? RS_CONFIRM : status.phase;
    }
    status.phase = ok ? RS_DONE : RS_FAILED;
    portEXIT_CRITICAL(&lock);
    atomic_store(&running, false);
    vTaskDelete(NULL);
}
bool read_sync_start(bool is_host, bool hotspot, const char* name) {
    if (atomic_exchange(&running, true)) return false;
    atomic_store(&stop, false);
    atomic_store(&confirmed, false);
    atomic_store(&scan_presented, false);
    atomic_store(&exchange_active, false);
    atomic_store(&refresh_pause_req, false);
    atomic_store(&worker_paused, false);
    host = is_host;
    ap = hotspot;
    snprintf(ssid, sizeof(ssid), "%s", name ? name : "");
    peer = 0;
    io_until = 0;
    const char* label = app_settings_device_name();
    memset(device_name, 0, sizeof(device_name));
    strcpy(device_name, label && valid_name(label) ? label : "mogo");
    portENTER_CRITICAL(&lock);
    status = (rs_status_t){ .phase = RS_WIFI };
    strcpy(status.name, device_name);
    portEXIT_CRITICAL(&lock);
    if (xTaskCreate(worker, "reading-sync", 16384, NULL, 4, NULL) != pdPASS) {
        phase(RS_FAILED);
        atomic_store(&running, false);
        return false;
    }
    return true;
}
bool read_sync_choose(const char* ip) {
    struct in_addr a;
    if (!ip || inet_pton(AF_INET, ip, &a) != 1) return false;
    portENTER_CRITICAL(&lock);
    bool ok = status.phase == RS_DISCOVER && !peer && local_peer(a.s_addr);
    if (ok) peer = a.s_addr;
    portEXIT_CRITICAL(&lock);
    return ok;
}
void read_sync_confirm(void) {
    atomic_store(&confirmed, true);
}
void read_sync_scan_presented(void) {
    atomic_store(&scan_presented, true);
}
bool read_sync_pause_for_refresh(unsigned timeout_ms) {
    if (!atomic_load_explicit(&exchange_active, memory_order_acquire) || cancelled()) return false;
    atomic_store_explicit(&refresh_pause_req, true, memory_order_release);
    const int64_t until = now() + (int64_t)timeout_ms;
    while (!cancelled() && atomic_load_explicit(&exchange_active, memory_order_acquire) &&
           !atomic_load_explicit(&worker_paused, memory_order_acquire) && now() < until) {
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    if (!cancelled() && atomic_load_explicit(&exchange_active, memory_order_acquire) &&
        atomic_load_explicit(&worker_paused, memory_order_acquire))
        return true;
    atomic_store_explicit(&refresh_pause_req, false, memory_order_release);
    return false;
}
void read_sync_resume_after_refresh(void) {
    atomic_store_explicit(&refresh_pause_req, false, memory_order_release);
}
void read_sync_stop(void) {
    atomic_store(&stop, true);
    atomic_store_explicit(&refresh_pause_req, false, memory_order_release);
    while (atomic_load(&running)) vTaskDelay(pdMS_TO_TICKS(10));
}
