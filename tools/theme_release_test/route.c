// 验证真实选线函数，用脚本化 HTTP 结果替代无线链路。/ Test the real routing functions with scripted HTTP results.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "theme_bg_release.h"
typedef int network_bearer_t;
enum { NETWORK_BEARER_CELLULAR = 2, REQ_SYNC_CATALOG = 0 };
static bool s_signed, s_mirror, s_ready, s_req_nav, cancel, changed, bad_hash, hard_failure;
static int s_req_kind, primary, mirror, loads;
static const char* s_req_pack = "city";
static theme_bg_release_t s_release;
static bool is_cancelled(void) {
    return cancel;
}
static bool release_current(void) {
    return s_ready;
}
static void vTaskDelay(int n) {
    (void)n;
}
#define pdMS_TO_TICKS(n) (n)
static const char hex[] = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
const char* theme_bg_release_digest(const theme_bg_release_t* r, const char* p) {
    return p ? r->packs[0].digest : r->catalog;
}
bool theme_bg_release_hash_matches(const char* body, const char* h) {
    return !strcmp(body, "verified") && !strcmp(h, hex) && !bad_hash;
}
static bool http_get_json_once(const char* p, char* body, size_t cap, int bearer, bool* retryable) {
    (void)bearer;
    const char* expect = s_req_nav
        ? NAV_RELEASE_OBJECT "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
        : THEME_RELEASE_OBJECT "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    assert(!strcmp(p, expect));
    if (s_mirror) {
        mirror++;
        snprintf(body, cap, "verified");
        return true;
    }
    primary++;
    *retryable = !hard_failure;
    return false;
}
static bool load_release(int bearer, bool* retryable) {
    (void)bearer;
    (void)retryable;
    loads++;
    assert(s_mirror);
    s_ready = true;
    if (changed) s_release.packs[0].digest[0] = 'f';
    return true;
}
#include "route_impl.inc"
static void reset(bool nav) {
    s_signed = s_ready = true;
    s_req_nav = nav;
    s_mirror = cancel = changed = bad_hash = hard_failure = false;
    primary = mirror = loads = 0;
    s_req_kind = 1;
    strcpy(s_release.packs[0].digest, hex);
    strcpy(s_release.catalog, hex);
}
int main(void) {
    char body[16];
    for (int nav = 0; nav <= 1; nav++) {
        const char* p = nav ? "/api/v2/components/theme-backgrounds/mogo_nav_bar"
                            : "/api/v2/components/theme-backgrounds/city";
        for (int bearer = 1; bearer <= 2; bearer++) {
            reset(nav != 0);
            assert(http_get_json(p, body, sizeof(body), bearer));
            assert(primary == 1 && mirror == 1 && loads == 1);
            assert(http_get_json(p, body, sizeof(body), bearer));
            assert(primary == 1 && mirror == 2 && loads == 1);
            if (nav) {
                reset(true);
                s_req_kind = REQ_SYNC_CATALOG;
                assert(http_get_json("/api/v2/components/theme-backgrounds?slot=nav", body, sizeof(body), bearer));
                assert(primary == 1 && mirror == 1 && loads == 1);
            }
            reset(nav != 0);
            hard_failure = true;
            assert(!http_get_json(p, body, sizeof(body), bearer) && loads == 0);
            reset(nav != 0);
            changed = true;
            assert(!http_get_json(p, body, sizeof(body), bearer) && mirror == 0 && !s_ready);
            reset(nav != 0);
            bad_hash = true;
            assert(!http_get_json(p, body, sizeof(body), bearer));
            reset(nav != 0);
            cancel = true;
            assert(!http_get_json(p, body, sizeof(body), bearer) && loads == 0 && primary == 0);
        }
    }
    puts("theme_release: Wi-Fi/cellular routing policy passed");
}
