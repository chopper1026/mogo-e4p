// 对真实固件验签器执行兼容性、时限和回滚回归。/ Exercise the actual firmware verifier, expiry and rollback floor.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "nvs.h"
#include "theme_bg_release.h"
static uint64_t floors[3], pending;
static bool fail_commit;
int nvs_open(const char* ns, int mode, nvs_handle_t* h) {
    assert(mode == NVS_READWRITE);
    if (!strcmp(ns, "theme_release")) *h = 0;
    else if (!strcmp(ns, "weather_bg_rel")) *h = 1;
    else if (!strcmp(ns, "nav_bg_rel")) *h = 2;
    else assert(false);
    return ESP_OK;
}
int nvs_get_u64(nvs_handle_t h, const char* k, uint64_t* v) {
    assert(h < 3 && !strcmp(k, "version"));
    *v = floors[h];
    return *v ? ESP_OK : ESP_ERR_NVS_NOT_FOUND;
}
int nvs_set_u64(nvs_handle_t h, const char* k, uint64_t v) {
    assert(h < 3 && !strcmp(k, "version"));
    pending = v;
    return ESP_OK;
}
int nvs_commit(nvs_handle_t h) {
    assert(h < 3);
    if (fail_commit) return -1;
    floors[h] = pending;
    return ESP_OK;
}
void nvs_close(nvs_handle_t h) {
    assert(h < 3);
}
int main(int argc, char** argv) {
    assert(argc == 6);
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
    assert(!nav_bg_release_verify(wire, n, argv[2], 1800000000, &r));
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
    // Nav background signed release (multi-pack + empty catalog) with independent floor.
    file = fopen(argv[4], "rb");
    assert(file);
    n = fread(wire, 1, sizeof(wire) - 1, file);
    fclose(file);
    assert(nav_bg_release_verify(wire, n, argv[2], 1800000000, &r));
    assert(r.version == 45 && r.count == 1 &&
           theme_bg_release_hash_matches("nav-cat", r.catalog) &&
           theme_bg_release_hash_matches("mogo_nav_bar", theme_bg_release_digest(&r, "mogo_nav_bar")));
    assert(!theme_bg_release_verify(wire, n, argv[2], 1800000000, &r));
    assert(!weather_bg_release_verify(wire, n, argv[2], 1800000000, &w));
    assert(!nav_bg_release_verify(wire, n, argv[2], 1800086400, &r));
    wire[n - 2] ^= 1;
    assert(!nav_bg_release_verify(wire, n, argv[2], 1800000000, &r));
    assert(nav_bg_release_accept(45) && !nav_bg_release_accept(44) && floors[0] == 123 && floors[1] == 9);
    file = fopen(argv[5], "rb");
    assert(file);
    n = fread(wire, 1, sizeof(wire) - 1, file);
    fclose(file);
    assert(nav_bg_release_verify(wire, n, argv[2], 1800000000, &r));
    assert(r.version == 46 && r.count == 0 && theme_bg_release_hash_matches("nav-empty", r.catalog));
    assert(nav_bg_release_accept(46) && floors[2] == 46);
    puts("background releases: P-256 signature, cross-schema rejection, expiry and independent floors passed");
}
