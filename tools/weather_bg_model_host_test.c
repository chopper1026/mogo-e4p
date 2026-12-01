/*
 * SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
 *
 * 中文：天气组件云端 9 景背景模型与 PNG 校验宿主机回归测试。
 * English: Host regression tests for weather background manifest parsing and PNG header validation.
 */
#include "weather_bg_model.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void build_valid_png_header(uint8_t out[33], uint32_t w, uint32_t h, uint8_t depth, uint8_t color, uint8_t interlace) {
    static const uint8_t sig[8] = {0x89u, 'P', 'N', 'G', 0x0Du, 0x0Au, 0x1Au, 0x0Au};
    memset(out, 0, 33);
    memcpy(out, sig, 8);
    out[11] = 13u;
    memcpy(out + 12, "IHDR", 4);
    out[16] = (uint8_t)(w >> 24); out[17] = (uint8_t)(w >> 16); out[18] = (uint8_t)(w >> 8); out[19] = (uint8_t)w;
    out[20] = (uint8_t)(h >> 24); out[21] = (uint8_t)(h >> 16); out[22] = (uint8_t)(h >> 8); out[23] = (uint8_t)h;
    out[24] = depth;
    out[25] = color;
    out[26] = 0u;
    out[27] = 0u;
    out[28] = interlace;
}

int main(void) {
    const char *keys[] = {"sun", "rain", "cloud", "snow", "fog", "storm", "dust", "sleet", "overcast"};
    for (unsigned i = 0; i < WEATHER_BG_SCENE_COUNT; ++i) {
        weather_scene_t scene = (weather_scene_t)(WEATHER_SCENE_SUN + i);
        assert(strcmp(weather_bg_scene_key(scene), keys[i]) == 0);
        assert(strcmp(weather_bg_index_key((uint8_t)i), keys[i]) == 0);
        assert(weather_bg_scene_find_key(keys[i]) == (int)i);
    }
    assert(weather_bg_scene_key(WEATHER_SCENE_NEUTRAL) == NULL);
    assert(weather_bg_scene_key(WEATHER_SCENE_COUNT) == NULL);
    assert(weather_bg_scene_find_key("unknown") == -1);

    const char *valid_json =
        "{\"enabled\":true,\"revision\":7,\"width\":684,\"height\":472,\"totalCount\":9,\"uploadedCount\":2,"
        "\"items\":["
        "{\"key\":\"sun\",\"order\":1,\"name\":\"晴\",\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
        "\"sizeBytes\":31973,\"url\":\"/api/v2/components/weather/backgrounds/sun/image?v=0123\"},"
        "{\"key\":\"overcast\",\"order\":9,\"name\":\"阴\",\"sha256\":\"fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210\","
        "\"sizeBytes\":52157,\"url\":\"/api/v2/components/weather/backgrounds/overcast/image?v=fedc\"}"
        "]}";
    weather_bg_manifest_t man = {0};
    assert(weather_bg_manifest_parse(valid_json, strlen(valid_json), &man));
    assert(man.enabled && man.revision == 7u && man.width == 684u && man.height == 472u && man.item_count == 2u);
    assert(man.items[0].scene_index == 0u && man.items[0].size_bytes == 31973u);
    assert(man.items[1].scene_index == 8u && man.items[1].size_bytes == 52157u);

    // 拒绝错误尺寸、外链、路径穿越、重复场景及非法 SHA-256。/ Reject wrong geometry, external URL, traversal, duplicates and bad SHA-256.
    const char *bad_size = "{\"enabled\":true,\"revision\":1,\"width\":684,\"height\":200,\"items\":[]}";
    assert(!weather_bg_manifest_parse(bad_size, strlen(bad_size), &man));

    const char *bad_url =
        "{\"enabled\":true,\"revision\":1,\"width\":684,\"height\":472,\"items\":["
        "{\"key\":\"sun\",\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
        "\"sizeBytes\":1024,\"url\":\"https://evil.example/sun.png\"}]}";
    assert(!weather_bg_manifest_parse(bad_url, strlen(bad_url), &man));

    const char *bad_traversal =
        "{\"enabled\":true,\"revision\":1,\"width\":684,\"height\":472,\"items\":["
        "{\"key\":\"sun\",\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
        "\"sizeBytes\":1024,\"url\":\"/api/v2/components/weather/backgrounds/../sun/image\"}]}";
    assert(!weather_bg_manifest_parse(bad_traversal, strlen(bad_traversal), &man));

    const char *dup_scene =
        "{\"enabled\":true,\"revision\":1,\"width\":684,\"height\":472,\"items\":["
        "{\"key\":\"sun\",\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
        "\"sizeBytes\":1024,\"url\":\"/api/v2/components/weather/backgrounds/sun/image\"},"
        "{\"key\":\"sun\",\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
        "\"sizeBytes\":1024,\"url\":\"/api/v2/components/weather/backgrounds/sun/image\"}]}";
    assert(!weather_bg_manifest_parse(dup_scene, strlen(dup_scene), &man));

    uint8_t png[33];
    build_valid_png_header(png, 684, 472, 4, 0, 0);
    assert(weather_bg_png_header_valid(png, sizeof(png)));
    build_valid_png_header(png, 684, 472, 8, 0, 0);
    assert(weather_bg_png_header_valid(png, sizeof(png)));
    build_valid_png_header(png, 684, 200, 4, 0, 0);
    assert(!weather_bg_png_header_valid(png, sizeof(png)));
    build_valid_png_header(png, 684, 472, 4, 2, 0);
    assert(!weather_bg_png_header_valid(png, sizeof(png)));
    build_valid_png_header(png, 684, 472, 4, 0, 1);
    assert(!weather_bg_png_header_valid(png, sizeof(png)));
    assert(!weather_bg_png_header_valid(png, 16));

    uint8_t digest[32];
    for (unsigned i = 0; i < 32; ++i) digest[i] = (uint8_t)(i * 8u + 1u);
    char hex[65];
    weather_bg_sha256_hex(digest, hex);
    assert(strlen(hex) == 64u && strncmp(hex, "01091119", 8) == 0);

    puts("PASS: weather_bg_model manifest parsing, scene keys, PNG IHDR validation and SHA-256 hex formatting");
    return 0;
}
