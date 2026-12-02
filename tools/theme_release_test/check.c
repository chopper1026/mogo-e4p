// 对真实固件验签器执行兼容性、时限和回滚回归。/ Exercise the actual firmware verifier, expiry and rollback floor.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "nvs.h"
#include "theme_bg_release.h"
static uint64_t floors[2], pending;
static bool fail_commit;
int nvs_open(const char* ns, int mode, nvs_handle_t* h) {
    assert(mode == NVS_READWRITE);
    if (!strcmp(ns, "theme_release")) *h = 0;
    else if (!strcmp(ns, "weather_bg_rel")) *h = 1;
    else assert(false);
    return ESP_OK;
}
int nvs_get_u64(nvs_handle_t h, const char* k, uint64_t* v) {
    assert(h < 2 && !strcmp(k, "version"));
    *v = floors[h];
    return *v ? ESP_OK : ESP_ERR_NVS_NOT_FOUND;
}
int nvs_set_u64(nvs_handle_t h, const char* k, uint64_t v) {
    assert(h < 2 && !strcmp(k, "version"));
    pending = v;
    return ESP_OK;
}
int nvs_commit(nvs_handle_t h) {
    assert(h < 2);
    if (fail_commit) return -1;
    floors[h] = pending;
    return ESP_OK;
}
void nvs_close(nvs_handle_t h) {
    assert(h < 2);
}
int main(int argc, char** argv) {
    assert(argc == 4);
    FILE* file = fopen(argv[1], "rb");
    assert(file);
    char wire[THEME_RELEASE_LIMIT + 1] = { 0 };
    size_t n = fread(wire, 1, sizeof(wire) - 1, file);
    fclose(file);
    theme_bg_release_t r;
    assert(theme_bg_release_verify(wire, n, argv[2], 1800000000, &r));
    assert(
        r.version == 123 && r.count == 1 &&
        theme_bg_release_hash_matches("city", theme_bg_release_digest(&r, "city")));
    assert(!theme_bg_release_hash_matches("unexpected", r.catalog));
    assert(!theme_bg_release_digest(&r, "removed"));
    assert(!theme_bg_release_verify(wire, n, argv[2], 1799999999, &r));
    assert(!theme_bg_release_verify(wire, n, argv[2], 1800086400, &r));
    weather_bg_release_t w;
    assert(!weather_bg_release_verify(wire, n, argv[2], 1800000000, &w));
    wire[n - 2] ^= 1;
    assert(!theme_bg_release_verify(wire, n, argv[2], 1800000000, &r));
    assert(theme_bg_release_accept(123) && theme_bg_release_accept(123));
    assert(!theme_bg_release_accept(122));
    fail_commit = true;
    assert(!theme_bg_release_accept(124) && floors[0] == 123);
    file = fopen(argv[3], "rb");
    assert(file);
    n = fread(wire, 1, sizeof(wire) - 1, file);
    fclose(file);
    assert(weather_bg_release_verify(wire, n, argv[2], 1800000000, &w));
    assert(w.version == 9 && theme_bg_release_hash_matches("weather", w.manifest));
    assert(!weather_bg_release_verify(wire, n, argv[2], 0, &w));
    assert(!weather_bg_release_verify(wire, n, argv[2], 1800086400, &w));
    assert(!theme_bg_release_verify(wire, n, argv[2], 1800000000, &r));
    wire[n - 2] ^= 1;
    assert(!weather_bg_release_verify(wire, n, argv[2], 1800000000, &w));
    fail_commit = false;
    assert(weather_bg_release_accept(9) && !weather_bg_release_accept(8) && floors[0] == 123);
    puts("background releases: P-256 signature, cross-schema rejection, expiry and independent floors passed");
}
