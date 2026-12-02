/*
 * SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
 *
 * 中文：天气组件 9 景云端背景的主备同步、SHA-256 校验、TF 卡原子缓存与生命周期交还。
 * English: Primary and backup sync, SHA-256 verification, atomic TF caching and lifecycle handoff for weather backgrounds.
 *
 * 冻结：因官方站点可能跨境不可达，天气背景优先官方 HTTPS，传输失败才退到预置 IP；
 * 备用清单必须有未过期官方签名，图片必须匹配可信清单，不跟随重定向或外链；
 * 下载中不修改用户书籍或设置，失卡不读卡，休眠/USB/格式化前必须经 quiesce 交还存储与网络。
 * Frozen: Prefer official HTTPS; use the pinned backup IP only on transport failure for cross-border outages.
 * Backup manifests require a fresh official signature, images must match a trusted manifest, and redirects and external URLs are refused;
 * never alter user books or settings, never touch TF on media-lost, and always hand off via quiesce.
 */
#include "weather_bg_service.h"
#include "theme_bg_release.h"
#include "../settings/settings.h"
#include "../time/time_sync_policy.h"
#include "../ui/ui_locale.h"
#include "ble_page_turner.h"
#include "board_sd.h"
#include "epdiy.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_tls_errors.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "memory_manager.h"
#include "memory_peak.h"
#include "network_http.h"
#include "network_service.h"
#include "ota_online.h"
#include "psa/crypto.h"
#include <arpa/inet.h>
#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef CONFIG_PICO_COMPONENT_API_ORIGIN
#define CONFIG_PICO_COMPONENT_API_ORIGIN "https://mogo.mantake.shop"
#endif

#define WEATHER_BG_ROOT_DIR     "/sdcard/.readpico"
#define WEATHER_BG_BASE_DIR     "/sdcard/.readpico/weather-backgrounds"
#define WEATHER_BG_STAGING_DIR  "/sdcard/.readpico/weather-backgrounds/.staging"
#define WEATHER_BG_INDEX_PATH   WEATHER_BG_BASE_DIR "/index.bin"
#define WEATHER_BG_INDEX_TMP    WEATHER_BG_STAGING_DIR "/index.part"
#define WEATHER_BG_DL_PART      WEATHER_BG_STAGING_DIR "/dl.part"
#define WEATHER_BG_DL_BAK       WEATHER_BG_STAGING_DIR "/dl.bak"

#define WEATHER_BG_TASK_STACK_BYTES  10240u
#define WEATHER_BG_SESSION_US        (120LL * 1000000LL)
#define WEATHER_BG_CONNECT_US        (8LL * 1000000LL)
#define WEATHER_BG_RESPONSE_US       (8LL * 1000000LL)
#define WEATHER_BG_CELL_CONNECT_US   (20LL * 1000000LL)
#define WEATHER_BG_CELL_RESPONSE_US  (12LL * 1000000LL)
#define WEATHER_BG_IO_POLL_MS        200
#define WEATHER_BG_MIN_FREE_BYTES    (1024u * 1024u)

static const char *TAG = "weather_bg";

typedef struct {
    uint8_t present;
    uint8_t pad[3];
    uint32_t size_bytes;
    char sha256[65];
    uint8_t pad2[3];
} weather_bg_index_entry_t;

typedef struct {
    uint8_t magic[4];
    uint32_t version;
    uint32_t revision;
    weather_bg_index_entry_t entries[WEATHER_BG_SCENE_COUNT];
} weather_bg_index_t;

static SemaphoreHandle_t s_lock;
static atomic_bool s_busy;
static atomic_bool s_cancel;
static atomic_uint_fast32_t s_asset_gen = 1u;
static bool s_local_scanned;
static int64_t s_deadline;
static weather_bg_status_t s_status;
static weather_bg_index_t s_index;

static void lock_take(void) {
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
}

static void lock_give(void) {
    if (s_lock) xSemaphoreGive(s_lock);
}

static bool is_cancelled(void) {
    return atomic_load(&s_cancel) || esp_timer_get_time() >= s_deadline;
}

static bool ensure_dir(const char *path) {
    if (mkdir(path, 0755) == 0 || errno == EEXIST) return true;
    struct stat st = {0};
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool ensure_dirs(void) {
    return ensure_dir(WEATHER_BG_ROOT_DIR) &&
           ensure_dir(WEATHER_BG_BASE_DIR) &&
           ensure_dir(WEATHER_BG_STAGING_DIR);
}

static bool scene_file_path(uint8_t index, char *out, size_t cap) {
    const char *key = weather_bg_index_key(index);
    if (!key || !out || cap < 80u) return false;
    int n = snprintf(out, cap, WEATHER_BG_BASE_DIR "/%s.png", key);
    return n > 0 && (size_t)n < cap;
}

static bool file_exists_nonempty(const char *path, uint32_t *size_out) {
    struct stat st = {0};
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return false;
    if (st.st_size < (off_t)WEATHER_BG_PNG_MIN_BYTES || st.st_size > (off_t)WEATHER_BG_PNG_MAX_BYTES) return false;
    if (size_out) *size_out = (uint32_t)st.st_size;
    return true;
}

static bool safe_replace_file(const char *tmp_path, const char *dst_path) {
    bool had_dst = access(dst_path, F_OK) == 0;
    if (had_dst) {
        (void)unlink(WEATHER_BG_DL_BAK);
        if (rename(dst_path, WEATHER_BG_DL_BAK) != 0) return false;
    }
    if (rename(tmp_path, dst_path) != 0) {
        if (had_dst) (void)rename(WEATHER_BG_DL_BAK, dst_path);
        return false;
    }
    if (had_dst) (void)unlink(WEATHER_BG_DL_BAK);
    return true;
}

static bool save_index_file(const weather_bg_index_t *idx) {
    if (!idx || !ensure_dirs()) return false;
    FILE *f = fopen(WEATHER_BG_INDEX_TMP, "wb");
    if (!f) return false;
    bool ok = fwrite(idx, 1, sizeof(*idx), f) == sizeof(*idx) &&
              fflush(f) == 0 && fsync(fileno(f)) == 0;
    int close_err = fclose(f);
    if (!ok || close_err != 0) {
        (void)unlink(WEATHER_BG_INDEX_TMP);
        return false;
    }
    if (!safe_replace_file(WEATHER_BG_INDEX_TMP, WEATHER_BG_INDEX_PATH)) {
        (void)unlink(WEATHER_BG_INDEX_TMP);
        return false;
    }
    return true;
}

static void scan_local_files(void) {
    board_sd_info_t card = {0};
    if (board_sd_get_info(&card) != ESP_OK || !card.mounted) {
        lock_take();
        s_local_scanned = false;
        s_status.installed_mask = 0;
        s_status.installed_count = 0;
        lock_give();
        return;
    }

    weather_bg_index_t idx = {0};
    FILE *f = fopen(WEATHER_BG_INDEX_PATH, "rb");
    bool loaded = false;
    if (f) {
        loaded = fread(&idx, 1, sizeof(idx), f) == sizeof(idx) &&
                 memcmp(idx.magic, "MWBG", 4) == 0 && idx.version == 1u;
        fclose(f);
    }
    if (!loaded) {
        memset(&idx, 0, sizeof(idx));
        memcpy(idx.magic, "MWBG", 4);
        idx.version = 1u;
    }

    uint16_t mask = 0;
    uint8_t count = 0;
    for (uint8_t i = 0; i < WEATHER_BG_SCENE_COUNT; ++i) {
        char path[128];
        uint32_t fsize = 0;
        if (scene_file_path(i, path, sizeof(path)) && file_exists_nonempty(path, &fsize)) {
            mask |= (uint16_t)(1u << i);
            ++count;
            if (!idx.entries[i].present || idx.entries[i].size_bytes != fsize) {
                idx.entries[i].present = 1u;
                idx.entries[i].size_bytes = fsize;
                idx.entries[i].sha256[0] = '\0';
            }
        } else {
            idx.entries[i].present = 0u;
            idx.entries[i].size_bytes = 0u;
            idx.entries[i].sha256[0] = '\0';
        }
    }

    lock_take();
    bool changed = s_status.installed_mask != mask || !s_local_scanned;
    s_index = idx;
    s_local_scanned = true;
    s_status.installed_mask = mask;
    s_status.installed_count = count;
    if (changed) {
        ++s_status.revision;
        atomic_fetch_add(&s_asset_gen, 1u);
    }
    lock_give();
}

static int64_t verified_clock(void) {
    time_t now = time(NULL);
    uint32_t sync = app_settings_time_sync_last();
    return app_time_sync_clock_valid(sync) && now >= sync && now <= UINT32_MAX ? now : 0;
}

static bool mirror_configured(void) {
    struct in_addr addr;
    return inet_pton(AF_INET, CONFIG_MOGO_THEME_MIRROR_IPV4, &addr) == 1 &&
           strlen(CONFIG_MOGO_THEME_SIGNER_HEX) == 130u;
}

static bool build_origin_url(bool mirror, const char *path, char *out, size_t cap) {
    if (mirror) {
        size_t prefix = sizeof(WEATHER_RELEASE_OBJECT) - 1u;
        if (!mirror_configured() || (strcmp(path, WEATHER_RELEASE_INDEX) != 0 &&
            (strncmp(path, WEATHER_RELEASE_OBJECT, prefix) != 0 || strlen(path + prefix) != 64u ||
             strspn(path + prefix, "0123456789abcdef") != 64u))) return false;
        int n = snprintf(out, cap, "http://%s:%u%s", CONFIG_MOGO_THEME_MIRROR_IPV4,
                         (unsigned)CONFIG_MOGO_THEME_MIRROR_PORT, path);
        return n > 0 && (size_t)n < cap;
    }
    const char *origin = CONFIG_PICO_COMPONENT_API_ORIGIN;
    if (!origin || strncmp(origin, "https://", 8) != 0 || !path || path[0] != '/') return false;
    int n = snprintf(out, cap, "%s%s", origin, path);
    return n > 0 && (size_t)n < cap;
}

static int http_wait_ms(int64_t until) {
    int64_t rem = until - esp_timer_get_time();
    if (rem <= 0) return 0;
    int64_t ms = (rem + 999) / 1000;
    return ms > WEATHER_BG_IO_POLL_MS ? WEATHER_BG_IO_POLL_MS : (int)ms;
}

static esp_http_client_handle_t weather_http_client(esp_http_client_config_t *cfg, bool mirror,
        network_bearer_t bearer, network_http_session_t *session, esp_err_t *err) {
    if (!mirror) return network_http_client_init(cfg, bearer, session, err);
    // 和主题镜像一样，固定 IP 的明文 TCP 使用有界同步建连。/ Like themes, pinned-IP TCP uses a bounded synchronous connect.
    cfg->is_async = false;
    cfg->crt_bundle_attach = NULL;
    cfg->timeout_ms = 1000;
    return esp_http_client_init(cfg);
}

static bool can_retry_http(bool mirror, bool transport_err, esp_http_client_handle_t client) {
    if (!transport_err || is_cancelled()) return false;
    // TLS 证书错误不是主站不可达。/ Certificate rejection is not an origin outage.
    int flags = 0;
    if (!mirror) (void)esp_http_client_get_and_clear_last_tls_error(client, NULL, &flags);
    return flags == 0;
}

static bool http_get_json_once(bool mirror, const char *path, char *body, size_t cap,
                              network_bearer_t bearer, bool *retryable) {
    *retryable = false;
    char url[256];
    if (is_cancelled() || !build_origin_url(mirror, path, url, sizeof(url))) return false;

    const int64_t connect_us = bearer == NETWORK_BEARER_CELLULAR ? WEATHER_BG_CELL_CONNECT_US : WEATHER_BG_CONNECT_US;
    const int64_t response_us = bearer == NETWORK_BEARER_CELLULAR ? WEATHER_BG_CELL_RESPONSE_US : WEATHER_BG_RESPONSE_US;
    int64_t started = esp_timer_get_time();

    esp_http_client_config_t cfg = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = (int)(connect_us / 1000),
        .is_async = true,
        .disable_auto_redirect = true,
        .buffer_size = 1024,
        .buffer_size_tx = 1024,
    };
    network_http_session_t http_session = {0};
    esp_err_t init_err = ESP_OK;
    esp_http_client_handle_t client = weather_http_client(&cfg, mirror, bearer, &http_session, &init_err);
    if (!client) {
        *retryable = !mirror && !is_cancelled() && init_err == ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME;
        return false;
    }
    esp_http_client_set_header(client, "Accept", "application/json");
    esp_http_client_set_header(client, "Accept-Encoding", "identity");

    bool ok = false;
    bool transport_err = true;

    esp_err_t opened = ESP_FAIL;
    while (!is_cancelled() && esp_timer_get_time() - started < connect_us) {
        opened = esp_http_client_open(client, 0);
        if (opened != ESP_ERR_HTTP_EAGAIN) break;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    transport_err = opened != ESP_OK;
    if (is_cancelled() || opened != ESP_OK) goto done;

    int64_t until = esp_timer_get_time() + response_us;
    int64_t content_len = -1;
    while (!is_cancelled()) {
        int wait = http_wait_ms(until);
        if (wait <= 0) break;
        if (esp_http_client_set_timeout_ms(client, wait) != ESP_OK) break;
        content_len = esp_http_client_fetch_headers(client);
        if (content_len != -ESP_ERR_HTTP_EAGAIN) break;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    transport_err = content_len < 0 || esp_timer_get_time() >= until;
    if (is_cancelled() || transport_err) goto done;
    transport_err = false;

    int status = esp_http_client_get_status_code(client);
    if (status != 200) {
        transport_err = status >= 500 && status < 600;
        goto done;
    }

    if (content_len >= (int64_t)cap) goto done;
    size_t total = 0;
    transport_err = true;
    until = esp_timer_get_time() + response_us;
    while (!is_cancelled()) {
        int wait = http_wait_ms(until);
        if (wait <= 0) break;
        if (esp_http_client_set_timeout_ms(client, wait) != ESP_OK) break;
        size_t chunk = cap - 1u - total;
        if (chunk > 512u) chunk = 512u;
        if (chunk == 0) {
            transport_err = false;
            if (!esp_http_client_is_complete_data_received(client)) goto done;
            break;
        }
        int n = esp_http_client_read(client, body + total, (int)chunk);
        if (n == -ESP_ERR_HTTP_EAGAIN) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        if (n < 0) break;
        if (n == 0) {
            if (esp_http_client_is_complete_data_received(client)) transport_err = false;
            break;
        }
        total += (size_t)n;
        until = esp_timer_get_time() + response_us;
    }
    if (!is_cancelled() && !transport_err && total > 0 && !memchr(body, 0, total)) {
        body[total] = '\0';
        ok = true;
    }

done:
    *retryable = !ok && can_retry_http(mirror, transport_err, client);
    if (!mirror && !is_cancelled()) network_http_note_result(&http_session, !transport_err);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return ok;
}

static bool http_get_manifest(char *body, size_t cap, network_bearer_t bearer,
                              weather_bg_release_t *backup) {
    const char *primary = "/api/v2/components/weather/backgrounds";
    bool retryable = false;
    if (http_get_json_once(false, primary, body, cap, bearer, &retryable)) return true;
    if (!retryable || is_cancelled()) return false;
    if (!mirror_configured() || verified_clock() == 0) {
        if (bearer != NETWORK_BEARER_CELLULAR) return false;
        vTaskDelay(pdMS_TO_TICKS(200));
        return http_get_json_once(false, primary, body, cap, bearer, &retryable);
    }
    if (!http_get_json_once(true, WEATHER_RELEASE_INDEX, body, WEATHER_RELEASE_LIMIT + 1u, bearer, &retryable) ||
        !weather_bg_release_verify(body, strlen(body), CONFIG_MOGO_THEME_SIGNER_HEX, verified_clock(), backup)) {
        return false;
    }
    char path[sizeof(WEATHER_RELEASE_OBJECT) + 64u];
    snprintf(path, sizeof(path), WEATHER_RELEASE_OBJECT "%s", backup->manifest);
    return http_get_json_once(true, path, body, cap, bearer, &retryable) &&
           theme_bg_release_hash_matches(body, backup->manifest);
}

static bool download_item_once(
    const weather_bg_manifest_item_t *item,
    uint8_t *io_buf,
    size_t io_cap,
    network_bearer_t bearer,
    bool mirror,
    int64_t expires,
    bool *retryable
) {
    *retryable = false;
    char url[320];
    char final_path[128];
    char object[sizeof(WEATHER_RELEASE_OBJECT) + 64u];
    if (mirror) snprintf(object, sizeof(object), WEATHER_RELEASE_OBJECT "%s", item->sha256);
    int64_t now = expires ? verified_clock() : 0;
    if (is_cancelled() || (expires && (now == 0 || now >= expires)) || !build_origin_url(mirror, mirror ? object : item->url, url, sizeof(url)) ||
        !scene_file_path(item->scene_index, final_path, sizeof(final_path))) {
        return false;
    }

    const int64_t connect_us = bearer == NETWORK_BEARER_CELLULAR ? WEATHER_BG_CELL_CONNECT_US : WEATHER_BG_CONNECT_US;
    const int64_t response_us = bearer == NETWORK_BEARER_CELLULAR ? WEATHER_BG_CELL_RESPONSE_US : WEATHER_BG_RESPONSE_US;
    int64_t started = esp_timer_get_time();

    esp_http_client_config_t cfg = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = (int)(connect_us / 1000),
        .is_async = true,
        .disable_auto_redirect = true,
        .buffer_size = 2048,
        .buffer_size_tx = 1024,
    };
    network_http_session_t http_session = {0};
    esp_err_t init_err = ESP_OK;
    esp_http_client_handle_t client = weather_http_client(&cfg, mirror, bearer, &http_session, &init_err);
    if (!client) {
        *retryable = !mirror && !is_cancelled() && init_err == ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME;
        return false;
    }
    esp_http_client_set_header(client, "Accept", "image/png");
    esp_http_client_set_header(client, "Accept-Encoding", "identity");

    FILE *file = NULL;
    bool own_part = false;
    psa_hash_operation_t hash = PSA_HASH_OPERATION_INIT;
    bool hash_active = false;
    bool ok = false;
    bool transport_err = true;

    esp_err_t opened = ESP_FAIL;
    while (!is_cancelled() && esp_timer_get_time() - started < connect_us) {
        opened = esp_http_client_open(client, 0);
        if (opened != ESP_ERR_HTTP_EAGAIN) break;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    transport_err = opened != ESP_OK;
    if (is_cancelled() || opened != ESP_OK) goto done;

    int64_t until = esp_timer_get_time() + response_us;
    int64_t content_len = -1;
    while (!is_cancelled()) {
        int wait = http_wait_ms(until);
        if (wait <= 0) break;
        if (esp_http_client_set_timeout_ms(client, wait) != ESP_OK) break;
        content_len = esp_http_client_fetch_headers(client);
        if (content_len != -ESP_ERR_HTTP_EAGAIN) break;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    transport_err = content_len < 0 || esp_timer_get_time() >= until;
    if (is_cancelled() || transport_err) goto done;
    transport_err = false;

    int status = esp_http_client_get_status_code(client);
    if (status != 200) {
        // 官网清单中的新图片可能还未同步到备用站。/ A new primary-manifest object may not have reached the mirror yet.
        if (mirror && status == 404 && expires == 0) *retryable = true;
        transport_err = status >= 500 && status < 600;
        goto done;
    }
    if (content_len > 0 && ((uint64_t)content_len < WEATHER_BG_PNG_MIN_BYTES ||
                            (uint64_t)content_len > WEATHER_BG_PNG_MAX_BYTES ||
                            (uint32_t)content_len != item->size_bytes)) {
        goto done;
    }

    if (psa_crypto_init() != PSA_SUCCESS || psa_hash_setup(&hash, PSA_ALG_SHA_256) != PSA_SUCCESS) goto done;
    hash_active = true;

    if (!ensure_dirs()) goto done;
    file = fopen(WEATHER_BG_DL_PART, "wb");
    if (!file) goto done;
    own_part = true;

    uint8_t header[33];
    size_t header_len = 0;
    uint32_t total = 0;
    transport_err = true;
    until = esp_timer_get_time() + response_us;
    while (!is_cancelled()) {
        int wait = http_wait_ms(until);
        if (wait <= 0) break;
        if (esp_http_client_set_timeout_ms(client, wait) != ESP_OK) break;
        int n = esp_http_client_read(client, (char *)io_buf, (int)io_cap);
        if (n == -ESP_ERR_HTTP_EAGAIN) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        if (n < 0) break;
        if (n == 0) {
            if (esp_http_client_is_complete_data_received(client)) transport_err = false;
            break;
        }
        if (total + (uint32_t)n > WEATHER_BG_PNG_MAX_BYTES || total + (uint32_t)n > item->size_bytes) {
            transport_err = false;
            goto done;
        }
        if (header_len < sizeof(header)) {
            size_t copy = sizeof(header) - header_len;
            if (copy > (size_t)n) copy = (size_t)n;
            memcpy(header + header_len, io_buf, copy);
            header_len += copy;
        }
        if (psa_hash_update(&hash, io_buf, (size_t)n) != PSA_SUCCESS) {
            transport_err = false;
            goto done;
        }
        if (fwrite(io_buf, 1, (size_t)n, file) != (size_t)n) {
            transport_err = false;
            goto done;
        }
        total += (uint32_t)n;
        until = esp_timer_get_time() + response_us;
    }

    if (is_cancelled() || transport_err || total != item->size_bytes ||
        !weather_bg_png_header_valid(header, header_len)) {
        goto done;
    }

    uint8_t digest[32];
    size_t digest_len = 0;
    if (psa_hash_finish(&hash, digest, sizeof(digest), &digest_len) != PSA_SUCCESS || digest_len != 32u) {
        goto done;
    }
    hash_active = false;

    char hex[65];
    weather_bg_sha256_hex(digest, hex);
    if (strcmp(hex, item->sha256) != 0) {
        ESP_LOGW(TAG, "sha256 mismatch for weather scene %s", item->key);
        goto done;
    }

    if (fflush(file) != 0 || fsync(fileno(file)) != 0) goto done;
    int close_err = fclose(file);
    file = NULL;
    now = expires ? verified_clock() : 0;
    if (close_err != 0 || is_cancelled() || (expires && (now == 0 || now >= expires))) goto done;

    if (!safe_replace_file(WEATHER_BG_DL_PART, final_path)) goto done;
    own_part = false;
    ok = true;

done:
    if (hash_active) psa_hash_abort(&hash);
    if (file) fclose(file);
    if (own_part) (void)unlink(WEATHER_BG_DL_PART);
    *retryable = !ok && !is_cancelled() && (*retryable || can_retry_http(mirror, transport_err, client));
    if (!mirror && !is_cancelled()) network_http_note_result(&http_session, !transport_err);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return ok;
}

static bool download_item(const weather_bg_manifest_item_t *item, uint8_t *io_buf, size_t io_cap,
                          network_bearer_t bearer, bool *mirror, int64_t expires) {
    bool retryable = false;
    if (*mirror) {
        if (download_item_once(item, io_buf, io_cap, bearer, true, expires, &retryable)) return true;
        // 只有官网清单可跨站取同一摘要；不把镜像清单的旧 URL 交给官网。/ Only primary manifests can route the same digest across sites.
        if (expires || !retryable || is_cancelled() ||
            !download_item_once(item, io_buf, io_cap, bearer, false, 0, &retryable)) return false;
        *mirror = false;
        return true;
    }
    if (download_item_once(item, io_buf, io_cap, bearer, false, 0, &retryable)) return true;
    if (!retryable || is_cancelled()) return false;
    // 不更换清单；只有原图摘要匹配才可切换后续图片。/ Keep the same manifest; switch later images only after a digest match.
    if (mirror_configured()) {
        if (!download_item_once(item, io_buf, io_cap, bearer, true, 0, &retryable)) return false;
        *mirror = true;
        return true;
    }
    if (bearer != NETWORK_BEARER_CELLULAR) return false;
    vTaskDelay(pdMS_TO_TICKS(200));
    return download_item_once(item, io_buf, io_cap, bearer, false, 0, &retryable);
}

static bool accept_backup(const weather_bg_release_t *release, uint32_t revision) {
    lock_take();
    uint32_t local_revision = s_index.revision;
    lock_give();
    if (revision < local_revision || is_cancelled() || !epd_flash_begin()) return false;
    int64_t now = verified_clock();
    bool ok = !is_cancelled() && now > 0 && now < release->expires && weather_bg_release_accept(release->version);
    epd_flash_end();
    return ok;
}

static void set_result(weather_bg_state_t state, const char *notice) {
    lock_take();
    s_status.state = state;
    snprintf(s_status.notice, sizeof(s_status.notice), "%s", ui_tr(notice));
    ++s_status.revision;
    lock_give();
}

static void set_worker_result(weather_bg_state_t state, const char *notice) {
    lock_take();
    s_status.state = state;
    snprintf(s_status.notice, sizeof(s_status.notice), "%s", ui_tr(notice));
    lock_give();
}

static void sync_worker(void *arg) {
    memory_peak_token_t peak_token = (memory_peak_token_t)(uintptr_t)arg;

    char *json_buf = is_cancelled() ? NULL : mm_alloc(MM_OWNER_NETWORK, MM_POOL_PSRAM, WEATHER_BG_BODY_LIMIT + 1u, 0, 0);
    uint8_t *io_buf = is_cancelled() ? NULL : mm_alloc(MM_OWNER_NETWORK, MM_POOL_PSRAM, 4096u, 0, 0);
    weather_bg_manifest_t *manifest = is_cancelled() ? NULL : mm_alloc(MM_OWNER_NETWORK, MM_POOL_PSRAM, sizeof(*manifest), 0, 0);
    weather_bg_index_t *local_idx = is_cancelled() ? NULL : mm_alloc(MM_OWNER_NETWORK, MM_POOL_PSRAM, sizeof(*local_idx), 0, 0);
    memory_peak_finish(peak_token);

    network_lease_t lease = {0};

    if (is_cancelled()) {
        set_worker_result(WEATHER_BG_STATE_CANCELLED, "已取消下载");
        goto done;
    }
    if (!json_buf || !io_buf || !manifest || !local_idx) {
        set_worker_result(WEATHER_BG_STATE_FAILED, "内存不足，请稍后重试");
        goto done;
    }

    board_sd_info_t card = {0};
    if (board_sd_get_info(&card) != ESP_OK || !card.mounted) {
        set_worker_result(WEATHER_BG_STATE_NO_CARD, "请先插入 TF 卡");
        goto done;
    }
    if (board_sd_refresh_space() != ESP_OK || board_sd_get_info(&card) != ESP_OK || !card.mounted) {
        set_worker_result(WEATHER_BG_STATE_NO_CARD, "TF 卡暂不可用");
        goto done;
    }
    if (card.free_bytes < WEATHER_BG_MIN_FREE_BYTES) {
        set_worker_result(WEATHER_BG_STATE_NO_SPACE, "TF 卡可用空间不足");
        goto done;
    }
    if (ble_pt_connected()) {
        set_worker_result(WEATHER_BG_STATE_UNAVAILABLE, "翻页器正在使用，请先关闭蓝牙");
        goto done;
    }

    lock_take();
    bool scanned = s_local_scanned;
    lock_give();
    if (!scanned) scan_local_files();

    // 等在途 EPD 扫描完成后再发起联网，避免 Wi-Fi 初始化抢占导致欠载降频。
    // Wait for any active EPD scan before acquiring network to avoid underrun during Wi-Fi init.
    bool display_held = pico_online_display_begin();
    pico_online_display_end(display_held);
    if (is_cancelled()) {
        set_worker_result(WEATHER_BG_STATE_CANCELLED, "已取消下载");
        goto done;
    }

    esp_err_t acquire = network_service_acquire(NETWORK_USE_WEATHER_MANUAL, &lease);
    if (acquire != ESP_OK || !network_service_wait_ready_cancelable(&lease, 30000, is_cancelled)) {
        const char *hint = memory_peak_hint(acquire);
        set_worker_result(is_cancelled() ? WEATHER_BG_STATE_CANCELLED : WEATHER_BG_STATE_UNAVAILABLE,
                          is_cancelled() ? "已取消下载" : (hint ? hint : "当前联网方式不可用，请检查网络设置"));
        goto done;
    }

    weather_bg_release_t backup = {0};
    if (!http_get_manifest(json_buf, WEATHER_BG_BODY_LIMIT + 1u, lease.bearer, &backup)) {
        set_worker_result(is_cancelled() ? WEATHER_BG_STATE_CANCELLED : WEATHER_BG_STATE_FAILED,
                          is_cancelled() ? "已取消下载" : "获取天气背景清单失败，请稍后重试");
        goto done;
    }
    if (!weather_bg_manifest_parse(json_buf, strlen(json_buf), manifest)) {
        set_worker_result(WEATHER_BG_STATE_FAILED, "天气背景清单格式异常");
        goto done;
    }
    bool mirror = backup.version != 0;
    if (mirror && !accept_backup(&backup, manifest->revision)) {
        set_worker_result(is_cancelled() ? WEATHER_BG_STATE_CANCELLED : WEATHER_BG_STATE_FAILED,
                          is_cancelled() ? "已取消下载" : "获取天气背景清单失败，请稍后重试");
        goto done;
    }
    if (!manifest->enabled) {
        set_worker_result(WEATHER_BG_STATE_DISABLED, "云端天气背景暂未开放");
        goto done;
    }
    if (manifest->item_count == 0) {
        set_worker_result(WEATHER_BG_STATE_EMPTY, "平台暂未上传天气背景");
        goto done;
    }

    lock_take();
    *local_idx = s_index;
    if (memcmp(local_idx->magic, "MWBG", 4) != 0 || local_idx->version != 1u) {
        memset(local_idx, 0, sizeof(*local_idx));
        memcpy(local_idx->magic, "MWBG", 4);
        local_idx->version = 1u;
    }
    local_idx->revision = manifest->revision;
    s_status.total = manifest->item_count;
    s_status.done = 0;
    s_status.downloaded = 0;
    s_status.skipped = 0;
    s_status.failed = 0;
    lock_give();

    uint8_t downloaded = 0, skipped = 0, failed = 0;
    bool index_dirty = false;

    for (uint8_t i = 0; i < manifest->item_count && !is_cancelled(); ++i) {
        const weather_bg_manifest_item_t *item = &manifest->items[i];
        uint8_t idx = item->scene_index;
        if (idx >= WEATHER_BG_SCENE_COUNT) continue;

        char final_path[128];
        uint32_t fsize = 0;
        bool up_to_date = local_idx->entries[idx].present &&
                          local_idx->entries[idx].size_bytes == item->size_bytes &&
                          strcmp(local_idx->entries[idx].sha256, item->sha256) == 0 &&
                          scene_file_path(idx, final_path, sizeof(final_path)) &&
                          file_exists_nonempty(final_path, &fsize) &&
                          fsize == item->size_bytes;

        if (up_to_date) {
            ++skipped;
        } else if (download_item(item, io_buf, 4096u, lease.bearer, &mirror, backup.expires)) {
            local_idx->entries[idx].present = 1u;
            local_idx->entries[idx].size_bytes = item->size_bytes;
            memcpy(local_idx->entries[idx].sha256, item->sha256, 65u);
            index_dirty = true;
            ++downloaded;
        } else if (!is_cancelled()) {
            ++failed;
        }

        lock_take();
        s_status.done = (uint8_t)(downloaded + skipped + failed);
        s_status.downloaded = downloaded;
        s_status.skipped = skipped;
        s_status.failed = failed;
        lock_give();
    }

    if (index_dirty) {
        (void)save_index_file(local_idx);
        scan_local_files();
        atomic_fetch_add(&s_asset_gen, 1u);
    }

    lock_take();
    uint8_t installed = s_status.installed_count;
    lock_give();

    if (is_cancelled()) {
        set_worker_result(WEATHER_BG_STATE_CANCELLED, "已取消下载");
    } else if (failed == 0) {
        char msg[96];
        snprintf(msg, sizeof(msg), "%s（%u/%u）",
                 ui_tr(downloaded > 0 ? "天气背景已更新" : "本地天气背景已是最新"),
                 (unsigned)installed, (unsigned)WEATHER_BG_SCENE_COUNT);
        set_worker_result(WEATHER_BG_STATE_READY, msg);
    } else {
        char msg[96];
        snprintf(msg, sizeof(msg), "%s（%u/%u）",
                 ui_tr("部分下载失败，可稍后重试"),
                 (unsigned)installed, (unsigned)WEATHER_BG_SCENE_COUNT);
        set_worker_result(WEATHER_BG_STATE_FAILED, msg);
    }

done:
    network_service_release(&lease);
    if (local_idx) (void)mm_free(local_idx);
    if (manifest) (void)mm_free(manifest);
    if (io_buf) (void)mm_free(io_buf);
    if (json_buf) (void)mm_free(json_buf);
    lock_take();
    s_status.busy = false;
    ++s_status.revision;
    lock_give();
    atomic_store(&s_busy, false);
    vTaskDelete(NULL);
}

void weather_bg_service_init(void) {
    if (!s_lock) s_lock = xSemaphoreCreateMutex();
}

void weather_bg_refresh_local(void) {
    if (!s_lock) weather_bg_service_init();
    if (atomic_load(&s_busy)) return;
    scan_local_files();
}

void weather_bg_on_media_lost(void) {
    atomic_store(&s_cancel, true);
    lock_take();
    s_local_scanned = false;
    memset(&s_index, 0, sizeof(s_index));
    s_status.installed_mask = 0;
    s_status.installed_count = 0;
    ++s_status.revision;
    atomic_fetch_add(&s_asset_gen, 1u);
    lock_give();
}

void weather_bg_on_media_ready(void) {
    lock_take();
    s_local_scanned = false;
    ++s_status.revision;
    atomic_fetch_add(&s_asset_gen, 1u);
    lock_give();
}

uint16_t weather_bg_installed_mask(void) {
    if (!s_lock) return 0;
    lock_take();
    uint16_t mask = s_status.installed_mask;
    lock_give();
    return mask;
}

uint8_t weather_bg_installed_count(void) {
    if (!s_lock) return 0;
    lock_take();
    uint8_t count = s_status.installed_count;
    lock_give();
    return count;
}

uint32_t weather_bg_asset_generation(void) {
    return (uint32_t)atomic_load(&s_asset_gen);
}

void weather_bg_get_status(weather_bg_status_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!s_lock) return;
    lock_take();
    *out = s_status;
    lock_give();
}

bool weather_bg_busy(void) {
    return atomic_load(&s_busy);
}

bool weather_bg_resolve_scene_path(weather_scene_t scene, char *path_out, size_t path_cap) {
    if (!path_out || path_cap < 80u) return false;
    path_out[0] = '\0';
    if (scene < WEATHER_SCENE_SUN || scene >= WEATHER_SCENE_COUNT) return false;
    uint8_t idx = (uint8_t)(scene - WEATHER_SCENE_SUN);
    if (idx >= WEATHER_BG_SCENE_COUNT) return false;
    if (!s_lock) weather_bg_service_init();

    lock_take();
    bool scanned = s_local_scanned;
    lock_give();
    if (!scanned && !atomic_load(&s_busy)) scan_local_files();

    lock_take();
    bool installed = (s_status.installed_mask & (1u << idx)) != 0;
    lock_give();
    if (!installed) return false;

    char path[128];
    if (!scene_file_path(idx, path, sizeof(path)) || !file_exists_nonempty(path, NULL)) {
        return false;
    }
    snprintf(path_out, path_cap, "%s", path);
    return true;
}

bool weather_bg_start_sync_all(void) {
    if (!s_lock) weather_bg_service_init();
    if (atomic_load(&s_busy)) return false;

    memory_peak_token_t peak_token = 0;
    esp_err_t peak = memory_peak_try_begin(MEMORY_PEAK_WEATHER, &peak_token);
    if (peak != ESP_OK) {
        const char *hint = memory_peak_hint(peak);
        set_result(WEATHER_BG_STATE_UNAVAILABLE, hint ? hint : "资源切换中，请稍后重试");
        return false;
    }

    lock_take();
    s_deadline = esp_timer_get_time() + WEATHER_BG_SESSION_US;
    atomic_store(&s_cancel, false);
    atomic_store(&s_busy, true);
    s_status.state = WEATHER_BG_STATE_SYNCING;
    s_status.busy = true;
    s_status.total = WEATHER_BG_SCENE_COUNT;
    s_status.done = 0;
    s_status.downloaded = 0;
    s_status.skipped = 0;
    s_status.failed = 0;
    snprintf(s_status.notice, sizeof(s_status.notice), "%s", ui_tr("正在同步天气背景…"));
    ++s_status.revision;
    lock_give();

    if (xTaskCreate(sync_worker, "weather_bg_dl", WEATHER_BG_TASK_STACK_BYTES,
                    (void *)(uintptr_t)peak_token, tskIDLE_PRIORITY, NULL) == pdPASS) {
        return true;
    }

    memory_peak_finish(peak_token);
    atomic_store(&s_busy, false);
    lock_take();
    s_status.busy = false;
    s_status.state = WEATHER_BG_STATE_FAILED;
    snprintf(s_status.notice, sizeof(s_status.notice), "%s", ui_tr("内存不足，请稍后重试"));
    ++s_status.revision;
    lock_give();
    return false;
}

void weather_bg_cancel(void) {
    atomic_store(&s_cancel, true);
}

bool weather_bg_quiesce(unsigned timeout_ms) {
    if (!atomic_load(&s_busy)) return true;
    atomic_store(&s_cancel, true);
    int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000LL;
    while (atomic_load(&s_busy)) {
        if (esp_timer_get_time() >= deadline) return false;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    return true;
}

bool weather_bg_clear_cache(void) {
    if (!s_lock) weather_bg_service_init();
    if (atomic_load(&s_busy)) return false;

    for (uint8_t i = 0; i < WEATHER_BG_SCENE_COUNT; ++i) {
        char path[128];
        if (scene_file_path(i, path, sizeof(path))) (void)unlink(path);
    }
    (void)unlink(WEATHER_BG_INDEX_PATH);
    (void)unlink(WEATHER_BG_INDEX_TMP);
    (void)unlink(WEATHER_BG_DL_PART);
    (void)unlink(WEATHER_BG_DL_BAK);

    lock_take();
    memset(&s_index, 0, sizeof(s_index));
    s_local_scanned = true;
    s_status.installed_mask = 0;
    s_status.installed_count = 0;
    s_status.state = WEATHER_BG_STATE_IDLE;
    snprintf(s_status.notice, sizeof(s_status.notice), "%s", ui_tr("已清空天气背景，恢复默认底图"));
    ++s_status.revision;
    atomic_fetch_add(&s_asset_gen, 1u);
    lock_give();
    return true;
}
