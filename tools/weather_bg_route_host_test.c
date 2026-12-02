// 使用假传输测试固件的主备选线，不访问网络或 TF 卡。/ Exercise firmware failover with stub transport and no network or TF card.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "weather_bg_model.h"
#include "theme_bg_release.h"

typedef enum { NETWORK_BEARER_WIFI, NETWORK_BEARER_CELLULAR } network_bearer_t;
static bool configured = true, cancelled, authenticated = true, digest_matches = true;
static int64_t now = 100;
static unsigned primary_calls, mirror_calls;
static enum { OK, RETRYABLE, HARD, CANCEL } primary_result, mirror_result;

static bool mirror_configured(void) { return configured; }
static bool is_cancelled(void) { return cancelled; }
static int64_t verified_clock(void) { return now; }
#define CONFIG_MOGO_THEME_SIGNER_HEX "test-public-key"
#define pdMS_TO_TICKS(ms) (ms)
static void vTaskDelay(int ms) { assert(ms == 200); }

static bool transport(bool mirror, bool *retryable) {
    if (mirror) ++mirror_calls;
    else ++primary_calls;
    int result = mirror ? mirror_result : primary_result;
    *retryable = result == RETRYABLE || result == CANCEL;
    if (result == CANCEL) cancelled = true;
    return result == OK;
}

static bool http_get_json_once(bool mirror, const char *path, char *body, size_t cap,
                               network_bearer_t bearer, bool *retryable) {
    (void)bearer;
    assert(cap >= 2);
    assert(mirror ? strncmp(path, WEATHER_RELEASE_ROOT, strlen(WEATHER_RELEASE_ROOT)) == 0
                  : strcmp(path, "/api/v2/components/weather/backgrounds") == 0);
    strcpy(body, "x");
    return transport(mirror, retryable);
}

bool weather_bg_release_verify(const char *wire, size_t len, const char *key,
                               int64_t t, weather_bg_release_t *out) {
    assert(wire && len && key && t == now);
    *out = (weather_bg_release_t){.version = 7, .expires = 200,
        .manifest = "abababababababababababababababababababababababababababababababab"};
    return authenticated;
}

bool theme_bg_release_hash_matches(const char *body, const char *hex) {
    assert(body && strlen(hex) == 64);
    return digest_matches;
}

static bool download_item_once(const weather_bg_manifest_item_t *item, uint8_t *buf, size_t cap,
                                network_bearer_t bearer, bool mirror, int64_t expires, bool *retryable) {
    (void)item; (void)buf; (void)cap; (void)bearer;
    assert(mirror || !expires);
    return transport(mirror, retryable);
}

#include "weather_bg_route_impl.inc"

static void reset(void) {
    cancelled = false;
    configured = authenticated = digest_matches = true;
    now = 100;
    primary_calls = mirror_calls = 0;
    primary_result = mirror_result = OK;
}

int main(void) {
    char body[WEATHER_BG_BODY_LIMIT + 1];
    weather_bg_release_t backup = {0};
    reset();
    assert(http_get_manifest(body, sizeof(body), NETWORK_BEARER_WIFI, &backup));
    assert(primary_calls == 1 && mirror_calls == 0 && backup.version == 0);
    primary_result = RETRYABLE;
    assert(http_get_manifest(body, sizeof(body), NETWORK_BEARER_CELLULAR, &backup));
    assert(primary_calls == 2 && mirror_calls == 2 && backup.version == 7);
    authenticated = false;
    assert(!http_get_manifest(body, sizeof(body), NETWORK_BEARER_WIFI, &backup) && mirror_calls == 3);
    authenticated = true;
    digest_matches = false;
    assert(!http_get_manifest(body, sizeof(body), NETWORK_BEARER_WIFI, &backup) && mirror_calls == 5);
    now = 0;
    assert(!http_get_manifest(body, sizeof(body), NETWORK_BEARER_WIFI, &backup) && mirror_calls == 5);
    primary_result = HARD;
    assert(!http_get_manifest(body, sizeof(body), NETWORK_BEARER_WIFI, &backup) && mirror_calls == 5);

    reset();
    bool mirror = false;
    weather_bg_manifest_item_t item = {0};
    uint8_t buf[1];
    assert(download_item(&item, buf, sizeof(buf), NETWORK_BEARER_WIFI, &mirror, 0));
    assert(!mirror && primary_calls == 1 && mirror_calls == 0);
    primary_result = RETRYABLE;
    assert(download_item(&item, buf, sizeof(buf), NETWORK_BEARER_WIFI, &mirror, 0));
    assert(mirror && primary_calls == 2 && mirror_calls == 1);
    mirror_result = RETRYABLE;
    primary_result = OK;
    assert(download_item(&item, buf, sizeof(buf), NETWORK_BEARER_WIFI, &mirror, 0));
    assert(!mirror && primary_calls == 3 && mirror_calls == 2);
    mirror = true;
    assert(!download_item(&item, buf, sizeof(buf), NETWORK_BEARER_WIFI, &mirror, 200));
    assert(mirror && primary_calls == 3 && mirror_calls == 3);
    mirror = false;
    primary_result = HARD;
    assert(!download_item(&item, buf, sizeof(buf), NETWORK_BEARER_WIFI, &mirror, 0));
    primary_result = CANCEL;
    assert(!download_item(&item, buf, sizeof(buf), NETWORK_BEARER_WIFI, &mirror, 0));
    assert(!mirror && primary_calls == 5 && mirror_calls == 3);
    puts("weather backgrounds: primary preference, signature and digest gate, image failover and cancellation passed");
}
