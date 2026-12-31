#!/usr/bin/env python3
"""中文：二十四节气主题背景的离线节气日历、配置/清单解析、PNG校验与前景护边合成宿主回归。
English: Host regression for 24-solar-term calendar lookup, theme-bg model/manifest/PNG validation, and header halo compositing.
"""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

UNIT = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "calendar.h"
#include "theme_bg_model.h"
#include "ui_header_bg.h"

static uint8_t packed_get(const uint8_t *buf, int stride, int x, int y) {
    uint8_t b = buf[y * stride + (x >> 1)];
    return (x & 1) ? (uint8_t)(b & 0x0Fu) : (uint8_t)(b >> 4);
}
static void packed_set(uint8_t *buf, int stride, int x, int y, uint8_t nib) {
    uint8_t *p = &buf[y * stride + (x >> 1)];
    if (x & 1) *p = (uint8_t)((*p & 0xF0u) | (nib & 0x0Fu));
    else *p = (uint8_t)((*p & 0x0Fu) | ((nib & 0x0Fu) << 4));
}

#include "custom_bg_store.h"

static void test_personal(void) {
    const char *root = CUSTOM_BG_ROOT "/custom-backgrounds/header/";
    custom_bg_album_t a, other;
    char file[256], backup[256], id[17];
    uint8_t data[262144];
    FILE *fp = fopen(CUSTOM_BG_ROOT "/sample.png", "rb");
    assert(fp);
    size_t n = fread(data, 1, sizeof(data), fp);
    fclose(fp);
    assert(custom_bg_png_valid(false, data, n));
    assert(!custom_bg_png_valid(true, data, n));
    assert(!custom_bg_png_valid(false, data, n-1));
    data[50]^=1;
    assert(!custom_bg_png_valid(false, data, n));
    data[50]^=1;
    assert(custom_bg_load(false, &a) && !a.count);
    assert(!custom_bg_name_valid("a\xff") && !custom_bg_name_valid("\xe4\xb8"));
    assert(!custom_bg_name_valid("a\n") && custom_bg_name_valid("书架🌙"));
    assert(!custom_bg_add(false, &a, "../invalid", "Photo", data, n));
    for (unsigned i = 0; i < 32; ++i) {
        snprintf(id, sizeof(id), "%016x", i);
        assert(custom_bg_add(false, &a, id, "同名", data, n));
        assert(custom_bg_load(false, &a) && a.count == i+1);
    }
    assert(!custom_bg_add(false, &a, "abcd1234abcd1234", "Full", data, n));
    assert(custom_bg_load(true, &other) && !other.count);
    assert(!custom_bg_path(false, &a, "../../index.bin", file, sizeof(file)));
    snprintf(file,sizeof(file),"%sindex.bin",root);
    snprintf(backup,sizeof(backup),"%sindex.bak",root);
    assert(!rename(file,backup));
    assert(custom_bg_load(false, &a) && a.count == 32);
    assert(custom_bg_remove(false, &a, "0000000000000001"));
    assert(custom_bg_load(false, &a) && a.count == 31 && !strcmp(a.entries[1].id,"0000000000000002"));
    assert(!custom_bg_remove(false, &a, "0000000000000001"));
    fp = fopen(file,"wb"); assert(fp); fputs("broken",fp); fclose(fp);
    assert(!custom_bg_load(false, &a));
}

static void test_solar_term_calendar(void) {
    // 2026 关键边界验证：元旦=冬至(21)，2月3日=大寒(23)，2月4日=立春(0)，11月28日=小雪(19)
    assert(calendar_solar_term_for_date(2026, 1, 1) == 21);
    assert(calendar_solar_term_for_date(2026, 1, 4) == 21);
    assert(calendar_solar_term_for_date(2026, 1, 5) == 22); // 小寒
    assert(calendar_solar_term_for_date(2026, 1, 20) == 23); // 大寒
    assert(calendar_solar_term_for_date(2026, 2, 3) == 23);
    assert(calendar_solar_term_for_date(2026, 2, 4) == 0);  // 立春
    assert(calendar_solar_term_for_date(2026, 2, 18) == 1); // 雨水
    assert(calendar_solar_term_for_date(2026, 3, 20) == 3); // 春分
    assert(calendar_solar_term_for_date(2026, 6, 21) == 9); // 夏至
    assert(calendar_solar_term_for_date(2026, 9, 23) == 15); // 秋分
    assert(calendar_solar_term_for_date(2026, 11, 28) == 19); // 小雪
    assert(calendar_solar_term_for_date(2026, 12, 22) == 21); // 冬至

    // 确认整年遍历准确命中全部 24 个节气
    uint32_t seen = 0;
    static const int mdays[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    for (int m = 1; m <= 12; ++m) {
        for (int d = 1; d <= mdays[m - 1]; ++d) {
            int t = calendar_solar_term_for_date(2026, m, d);
            assert(t >= 0 && t < 24);
            seen |= (1u << t);
        }
    }
    assert(seen == ((1u << 24) - 1u));

    // 非法日期和未校准时间返回 -1
    assert(calendar_solar_term_for_date(1999, 12, 31) == -1);
    assert(calendar_solar_term_for_date(2100, 1, 1) == -1);
    assert(calendar_solar_term_for_date(2026, 2, 29) == -1);
    assert(calendar_solar_term_from_utc(0) == -1);
    assert(calendar_solar_term_from_utc(INT64_C(1704067199000)) == -1);
    // 2026-02-04 00:00:00 +08:00 = 2026-02-03 16:00:00 UTC = 1770134400s
    assert(calendar_solar_term_from_utc(INT64_C(1770134400000)) == 0);
}

static void test_model_and_manifest(void) {
    for (uint8_t i = 0; i < THEME_BG_TERM_COUNT; ++i) {
        const theme_bg_term_info_t *info = theme_bg_term_at(i);
        assert(info && info->index == i && info->key[0] && info->name[0]);
        assert(theme_bg_term_find_key(info->key) == (int)i);
    }
    assert(theme_bg_term_at(24) == NULL);
    assert(theme_bg_term_find_key("unknown") == -1);

    // 配置编解码与边界
    for (int m = 0; m <= 2; ++m) {
        for (uint8_t t = 0; t < 24; ++t) {
            uint8_t raw = theme_bg_config_encode((theme_bg_mode_t)m, t);
            assert(theme_bg_config_valid(raw));
            theme_bg_mode_t dm; uint8_t dt;
            theme_bg_config_decode(raw, &dm, &dt);
            assert(dm == (theme_bg_mode_t)m && dt == t);
        }
    }
    assert(!theme_bg_config_valid((3u << 5) | 0u));
    assert(!theme_bg_config_valid((0u << 5) | 24u));

    // 自动轮转（含部分安装回溯）与固定自定义模式
    uint32_t four = (1u << 0) | (1u << 13) | (1u << 15) | (1u << 20); // 立春/处暑/秋分/大雪
    assert(theme_bg_resolve_term(THEME_BG_MODE_OFF, 0, 0, four) == -1);
    assert(theme_bg_resolve_term(THEME_BG_MODE_AUTO, 0, 0, four) == 0);
    assert(theme_bg_resolve_term(THEME_BG_MODE_AUTO, 0, 5, four) == 0);   // 谷雨回溯至立春
    assert(theme_bg_resolve_term(THEME_BG_MODE_AUTO, 0, 14, four) == 13); // 白露回溯至处暑
    assert(theme_bg_resolve_term(THEME_BG_MODE_AUTO, 0, 23, four) == 20); // 大寒回溯至大雪
    // 跨年回溯：仅安装大雪(20)，在立春(0)时回溯至大雪(20)
    assert(theme_bg_resolve_term(THEME_BG_MODE_AUTO, 0, 0, (1u << 20)) == 20);
    assert(theme_bg_resolve_term(THEME_BG_MODE_AUTO, 0, -1, four) == -1);
    assert(theme_bg_resolve_term(THEME_BG_MODE_AUTO, 0, 0, 0) == -1);
    // 固定模式不受当前节气影响
    assert(theme_bg_resolve_term(THEME_BG_MODE_FIXED, 15, -1, four) == 15);
    assert(theme_bg_resolve_term(THEME_BG_MODE_FIXED, 15, 0, four) == 15);
    assert(theme_bg_resolve_term(THEME_BG_MODE_FIXED, 1, 0, four) == -1);

    // 清单解析与安全拒绝
    const char *good_json =
        "{\"code\":\"solar_terms\",\"name\":\"二十四节气\",\"enabled\":true,\"revision\":7,"
        "\"width\":684,\"height\":200,\"totalCount\":24,\"uploadedCount\":2,\"items\":["
        "{\"key\":\"lichun\",\"order\":1,\"name\":\"立春\","
        "\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
        "\"sizeBytes\":24512,"
        "\"url\":\"/api/v2/components/theme-backgrounds/solar_terms/items/lichun/image?v=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"},"
        "{\"key\":\"daxue\",\"order\":21,\"name\":\"大雪\","
        "\"sha256\":\"fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210\","
        "\"sizeBytes\":26100,"
        "\"url\":\"/api/v2/components/theme-backgrounds/solar_terms/items/daxue/image?v=fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210\"}"
        "]}";
    theme_bg_manifest_t m;
    assert(theme_bg_manifest_parse(good_json, strlen(good_json), &m));
    assert(m.enabled && m.revision == 7 && m.item_count == 2);
    assert(m.items[0].term_index == 0 && m.items[0].size_bytes == 24512);
    assert(m.items[1].term_index == 20 && m.items[1].size_bytes == 26100);

    const char *bad_url =
        "{\"code\":\"solar_terms\",\"enabled\":true,\"revision\":1,\"width\":684,\"height\":200,\"items\":["
        "{\"key\":\"lichun\",\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
        "\"sizeBytes\":24512,\"url\":\"https://evil.example/lichun.png\"}]}";
    assert(!theme_bg_manifest_parse(bad_url, strlen(bad_url), &m));

    const char *bad_traverse =
        "{\"code\":\"solar_terms\",\"enabled\":true,\"revision\":1,\"width\":684,\"height\":200,\"items\":["
        "{\"key\":\"lichun\",\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
        "\"sizeBytes\":24512,\"url\":\"/api/v2/components/theme-backgrounds/../secret\"}]}";
    assert(!theme_bg_manifest_parse(bad_traverse, strlen(bad_traverse), &m));

    // PNG 文件头校验
    uint8_t png[33] = {
        0x89,'P','N','G',0x0D,0x0A,0x1A,0x0A,
        0,0,0,13,'I','H','D','R',
        0,0,2,0xAC, // 684
        0,0,0,0xC8, // 200
        4, 0, 0, 0, 0,
        0,0,0,0
    };
    assert(theme_bg_png_header_valid(png, sizeof(png)));
    assert(!theme_bg_pack_png_valid(THEME_BG_NAV_PACK, png, sizeof(png)));
    png[23] = 104;
    assert(theme_bg_pack_png_valid(THEME_BG_NAV_PACK, png, sizeof(png)));
    assert(!theme_bg_png_header_valid(png, sizeof(png)));
    png[23] = 200;
    png[24] = 8; assert(theme_bg_png_header_valid(png, sizeof(png)));
    png[25] = 2; assert(!theme_bg_png_header_valid(png, sizeof(png))); // RGB 拒绝
    png[25] = 0; png[23] = 240; assert(!theme_bg_png_header_valid(png, sizeof(png))); // 旧高度 240 拒绝
    png[23] = 168; assert(!theme_bg_png_header_valid(png, sizeof(png))); // 旧高度 168 拒绝

    uint8_t digest[32];
    for (unsigned i = 0; i < 32; ++i) digest[i] = (uint8_t)i;
    char hex[65];
    theme_bg_sha256_hex(digest, hex);
    assert(strncmp(hex, "0001020304050607", 16) == 0 && strlen(hex) == 64);

    // 多主题目录解析与通用每日轮换解析
    assert(theme_bg_identifier_valid("city_architecture"));
    assert(!theme_bg_identifier_valid("../evil"));
    assert(!theme_bg_identifier_valid("UPPER"));
    const char *cat_json =
        "{\"packs\":["
        "{\"code\":\"solar_terms\",\"name\":\"二十四节气\",\"description\":\"传统水墨\","
        "\"rotationMode\":\"solar_term\",\"sortOrder\":10,\"enabled\":true,\"revision\":98,"
        "\"width\":684,\"height\":200,\"totalCount\":24,\"uploadedCount\":24},"
        "{\"code\":\"mogo_personal\",\"name\":\"Reserved\",\"enabled\":true,\"width\":684,\"height\":200},"
        "{\"code\":\"cities\",\"name\":\"城市建筑\",\"description\":\"天际线剪影\","
        "\"rotationMode\":\"daily\",\"sortOrder\":20,\"enabled\":true,\"revision\":3,"
        "\"width\":684,\"height\":200,\"totalCount\":12,\"uploadedCount\":4}"
        "]}";
    theme_bg_catalog_t cat;
    assert(theme_bg_catalog_parse(cat_json, strlen(cat_json), &cat));
    assert(cat.pack_count == 2);
    assert(strcmp(cat.packs[0].code, "solar_terms") == 0 && cat.packs[0].rotation == THEME_BG_ROTATION_SOLAR_TERM);
    assert(strcmp(cat.packs[1].code, "cities") == 0 && cat.packs[1].rotation == THEME_BG_ROTATION_DAILY);
    assert(cat.packs[1].total_count == 12 && cat.packs[1].uploaded_count == 4);

    const char *city_man_json =
        "{\"code\":\"cities\",\"name\":\"城市建筑\",\"description\":\"天际线\",\"rotationMode\":\"daily\","
        "\"enabled\":true,\"revision\":3,\"width\":684,\"height\":200,\"totalCount\":2,\"uploadedCount\":2,\"items\":["
        "{\"key\":\"shanghai_bund\",\"order\":1,\"name\":\"上海 · 外滩\",\"subtitle\":\"黄浦江天际线\","
        "\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
        "\"sizeBytes\":31200,\"url\":\"/api/v2/components/theme-backgrounds/cities/items/shanghai_bund/image?v=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"},"
        "{\"key\":\"beijing_cbd\",\"order\":2,\"name\":\"北京 · 国贸\",\"subtitle\":\"CBD 群楼\","
        "\"sha256\":\"fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210\","
        "\"sizeBytes\":29800,\"url\":\"/api/v2/components/theme-backgrounds/cities/items/beijing_cbd/image?v=fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210\"}"
        "]}";
    theme_bg_pack_manifest_t cman;
    assert(theme_bg_pack_manifest_parse(city_man_json, strlen(city_man_json), "cities", &cman));
    assert(cman.rotation == THEME_BG_ROTATION_DAILY && cman.item_count == 2);
    assert(strcmp(cman.items[0].subtitle, "黄浦江天际线") == 0);
    assert(!theme_bg_pack_manifest_parse(city_man_json, strlen(city_man_json), "other_pack", &cman));

    char nav_json[] = "{\"code\":\"mogo_nav_bar\",\"enabled\":true,\"revision\":2,\"width\":684,\"height\":104,\"items\":[]}";
    assert(theme_bg_pack_manifest_parse(nav_json, strlen(nav_json), THEME_BG_NAV_PACK, &cman));
    assert(cman.height == 104 && cman.width == 684);
    assert(theme_bg_nav_pack_manifest_parse(nav_json, strlen(nav_json), THEME_BG_NAV_PACK, &cman));
    memcpy(strstr(nav_json, "104"), "200", 3);
    assert(!theme_bg_pack_manifest_parse(nav_json, strlen(nav_json), THEME_BG_NAV_PACK, &cman));
    assert(!theme_bg_nav_pack_manifest_parse(nav_json, strlen(nav_json), THEME_BG_NAV_PACK, &cman));

    // 多套菜单栏目录解析、自定义 104px 清单与 pack/key 引用编解码
    const char *nav_cat_json =
        "{\"packs\":["
        "{\"code\":\"mogo_nav_bar\",\"name\":\"黑白淡墨\",\"description\":\"水墨底栏\","
        "\"rotationMode\":\"daily\",\"sortOrder\":15,\"enabled\":true,\"revision\":2,"
        "\"width\":684,\"height\":104,\"totalCount\":8,\"uploadedCount\":3},"
        "{\"code\":\"nav_seasons\",\"name\":\"四季风物\",\"description\":\"四季底栏\","
        "\"rotationMode\":\"daily\",\"sortOrder\":25,\"enabled\":true,\"revision\":1,"
        "\"width\":684,\"height\":104,\"totalCount\":4,\"uploadedCount\":2},"
        "{\"code\":\"solar_terms\",\"name\":\"二十四节气\",\"description\":\"顶部\","
        "\"rotationMode\":\"solar_term\",\"sortOrder\":10,\"enabled\":true,\"revision\":9,"
        "\"width\":684,\"height\":200,\"totalCount\":24,\"uploadedCount\":24}"
        "]}";
    theme_bg_catalog_t nav_cat;
    assert(theme_bg_nav_catalog_parse(nav_cat_json, strlen(nav_cat_json), &nav_cat));
    assert(nav_cat.pack_count == 2);
    assert(strcmp(nav_cat.packs[0].code, THEME_BG_NAV_PACK) == 0);
    assert(strcmp(nav_cat.packs[1].code, "nav_seasons") == 0);

    const char *custom_nav_man =
        "{\"code\":\"nav_seasons\",\"name\":\"四季风物\",\"enabled\":true,\"revision\":1,\"width\":684,\"height\":104,\"items\":[]}";
    assert(theme_bg_nav_pack_manifest_parse(custom_nav_man, strlen(custom_nav_man), "nav_seasons", &cman));
    assert(cman.height == 104);
    assert(!theme_bg_pack_manifest_parse(custom_nav_man, strlen(custom_nav_man), "nav_seasons", &cman));

    char rpack[THEME_BG_CODE_MAX], rkey[THEME_BG_CODE_MAX], rfmt[THEME_BG_NAV_REF_MAX];
    assert(theme_bg_nav_ref_parse("mist_ferry", rpack, sizeof(rpack), rkey, sizeof(rkey)));
    assert(!strcmp(rpack, THEME_BG_NAV_PACK) && !strcmp(rkey, "mist_ferry"));
    assert(theme_bg_nav_ref_format("nav_seasons", "spring_breeze", rfmt, sizeof(rfmt)));
    assert(!strcmp(rfmt, "nav_seasons/spring_breeze"));
    assert(theme_bg_nav_ref_parse(rfmt, rpack, sizeof(rpack), rkey, sizeof(rkey)));
    assert(!strcmp(rpack, "nav_seasons") && !strcmp(rkey, "spring_breeze"));
    assert(!theme_bg_nav_ref_parse("", rpack, sizeof(rpack), rkey, sizeof(rkey)));
    assert(!theme_bg_nav_ref_parse("../bad", rpack, sizeof(rpack), rkey, sizeof(rkey)));
    assert(!theme_bg_nav_ref_parse("nav_seasons/", rpack, sizeof(rpack), rkey, sizeof(rkey)));
    assert(!theme_bg_nav_ref_parse("a/b/c", rpack, sizeof(rpack), rkey, sizeof(rkey)));

    theme_bg_item_view_t city_views[3] = {
        { .key = "shanghai_bund", .name = "上海 · 外滩", .installed = false },
        { .key = "beijing_cbd",   .name = "北京 · 国贸", .installed = true },
        { .key = "hk_victoria",   .name = "香港 · 维港", .installed = true },
    };
    assert(theme_bg_resolve_pack_item(THEME_BG_MODE_OFF, THEME_BG_ROTATION_DAILY, "", 0, 100, city_views, 3) == -1);
    assert(theme_bg_resolve_pack_item(THEME_BG_MODE_AUTO, THEME_BG_ROTATION_DAILY, "", 0, -1, city_views, 3) == 1);
    assert(theme_bg_resolve_pack_item(THEME_BG_MODE_AUTO, THEME_BG_ROTATION_DAILY, "", 0, 100, city_views, 3) == 1);
    assert(theme_bg_resolve_pack_item(THEME_BG_MODE_AUTO, THEME_BG_ROTATION_DAILY, "", 0, 101, city_views, 3) == 2);
    assert(theme_bg_resolve_pack_item(THEME_BG_MODE_FIXED, THEME_BG_ROTATION_DAILY, "hk_victoria", 0, 100, city_views, 3) == 2);
    assert(theme_bg_resolve_pack_item(THEME_BG_MODE_FIXED, THEME_BG_ROTATION_DAILY, "shanghai_bund", 0, 100, city_views, 3) == -1);
}

static void test_header_compositor(void) {
    const int W = UI_HEADER_BG_WIDTH, H = UI_HEADER_BG_HEIGHT, stride = W / 2;
    uint8_t *fg = malloc((size_t)stride * H);
    uint8_t *bg = malloc((size_t)stride * H);
    uint8_t *work_a = malloc((size_t)W * UI_HEADER_BG_ACTIVE_HEIGHT);
    uint8_t *work_b = malloc((size_t)W * UI_HEADER_BG_ACTIVE_HEIGHT);
    uint8_t *bits = malloc(((size_t)W * UI_HEADER_BG_ACTIVE_HEIGHT + 7u) / 8u);
    assert(fg && bg && work_a && work_b && bits);

    memset(fg, 0xFF, (size_t)stride * H);
    // 背景设为均匀中灰 nibble=6，底缘 8 行（232..239）仍设成暗灰以验证合成器永不触碰 232..239
    memset(bg, 0x66, (size_t)stride * H);

    // 放一小块前景文字（100..110, 40..50）为黑色 0
    for (int y = 40; y < 50; ++y)
        for (int x = 100; x < 110; ++x)
            packed_set(fg, stride, x, y, 0);

    ui_header_bg_protect_t protect = {
        .has_circle = true, .circle_cx = 618, .circle_cy = 118, .circle_r = 30,
        .rect_count = 1,
        .rects = { {200, 90, 20, 54} },
    };

    ui_header_bg_composite_packed(fg, W, H, bg, (EpdRect){0, 0, W, H}, &protect, work_a, work_b, bits);

    // 1. 前景文字像素完全不变
    for (int y = 40; y < 50; ++y)
        for (int x = 100; x < 110; ++x)
            assert(packed_get(fg, stride, x, y) == 0);
    // 2. 紧贴前景 1px 保护环保持纯白，紧缩柔边在 2..5px 平滑淡出，7px 外恢复完整背景不抹白细笔
    assert(packed_get(fg, stride, 99, 45) == 15);
    assert(packed_get(fg, stride, 110, 45) == 15);
    assert(packed_get(fg, stride, 112, 45) > 6);
    assert(packed_get(fg, stride, 117, 45) == 6);
    // 3. 圆形头像内部和书脊矩形内部保持纯白
    assert(packed_get(fg, stride, 618, 118) == 15);
    assert(packed_get(fg, stride, 210, 115) == 15);
    // 4. 远离前景的空白区域（含底部 y=190）在无缓出时显现完整背景灰阶 6
    assert(packed_get(fg, stride, 400, 80) == 6);
    assert(packed_get(fg, stride, 20, 190) == 6);

    // 5. 首页 80px 实时余弦缓出（y=120..200）及局部重绘完全一致
    memset(fg, 0xFF, (size_t)stride * H);
    ui_header_bg_composite_packed_fade(fg, W, H, bg, (EpdRect){0, 0, W, H}, NULL, 200, UI_HEADER_BG_FADE_HOME_PX,
                                       work_a, work_b, bits);
    assert(packed_get(fg, stride, 400, 115) == 6);  // 缓出起点 y=120 之前保持原墨
    assert(packed_get(fg, stride, 400, 160) > 6);   // 中段明显淡化
    assert(packed_get(fg, stride, 400, 199) == 15); // 底缘完全收白

    // 局部重绘 y=168..200 与整帧结果逐像素一致
    uint8_t *fg_partial = malloc((size_t)stride * H);
    assert(fg_partial);
    memset(fg_partial, 0xFF, (size_t)stride * H);
    ui_header_bg_composite_packed_fade(fg_partial, W, H, bg, (EpdRect){0, 168, W, 32}, NULL, 200,
                                       UI_HEADER_BG_FADE_HOME_PX, work_a, work_b, bits);
    assert(memcmp(fg_partial + 168 * stride, fg + 168 * stride, (size_t)32 * stride) == 0);
    free(fg_partial);

    // 6. 书架、文件、设置的末 40px 淡出，不改各自下方的列表区域。
    // Fade the final 40px on Shelf, Files and Settings without painting below their cutoffs.
    const int cutoffs[] = {176, 200, 160};
    for (unsigned i = 0; i < sizeof(cutoffs) / sizeof(*cutoffs); ++i) {
        const int cutoff = cutoffs[i];
        memset(fg, 0xFF, (size_t)stride * H);
        ui_header_bg_composite_packed_fade(fg, W, H, bg, (EpdRect){0, 0, W, cutoff}, NULL,
                                           cutoff, UI_HEADER_BG_FADE_OTHER_PX, work_a, work_b, bits);
        assert(packed_get(fg, stride, 400, cutoff - 41) == 6);
        assert(packed_get(fg, stride, 400, cutoff - 24) > 6);
        assert(packed_get(fg, stride, 400, cutoff - 1) == 15);
        for (int y = cutoff; y < H; ++y)
            for (int x = 0; x < W; ++x)
                assert(packed_get(fg, stride, x, y) == 15);
    }

    free(fg); free(bg); free(work_a); free(work_b); free(bits);
}

static size_t physical_pixel(int x, int y, int pw, int ph, enum EpdRotation rotation) {
    switch (rotation) {
        case EPD_ROT_PORTRAIT: return (size_t)x * pw + pw - 1 - y;
        case EPD_ROT_INVERTED_LANDSCAPE: return (size_t)(ph - 1 - y) * pw + pw - 1 - x;
        case EPD_ROT_INVERTED_PORTRAIT: return (size_t)(ph - 1 - x) * pw + y;
        default: return (size_t)y * pw + x;
    }
}

static uint64_t raster_hash(const uint8_t *bytes, size_t size) {
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
    return hash;
}

static void test_header_pixel_equivalence(void) {
    enum { W = UI_HEADER_BG_WIDTH, H = UI_HEADER_BG_HEIGHT, STRIDE = W / 2 };
    // 样本覆盖整页、首页局刷、非对齐裁剪和极小护圈；参考摘要取自优化前的逐像素合成器。
    // Cover full pages, Home partial redraws, unaligned clipping and tiny halos; hashes come from the old pixel compositor.
    static const struct {
        EpdRect area;
        int bottom, fade;
        bool protect;
        uint64_t reference;
    } cases[] = {
        {{0, 0, W, H},    200, 80, true,  UINT64_C(0xbd1dc55f45a778cd)},
        {{0, 0, W, 168},  168, 80, true,  UINT64_C(0xf68dbf8430bd0e9c)},
        {{0, 0, W, 176},  176, 40, false, UINT64_C(0x600438adecb3c010)},
        {{0, 0, W, H},    200, 40, false, UINT64_C(0x38e6e407517e1e51)},
        {{0, 0, W, 160},  160, 40, false, UINT64_C(0x086ad930c734c501)},
        {{401, 37, 201, 110}, 200, 80, true, UINT64_C(0x64421e3c535595de)},
        {{-3, -4, 154, 51}, 0, 0, false, UINT64_C(0xef1323f3ac205152)},
        {{W - 5, 158, 11, 53}, 176, 40, false, UINT64_C(0xff5eb060e421c16e)},
        {{21, 22, 1, 1}, 0, 0, false, UINT64_C(0x5115ab8c995352a0)},
        {{42, 9, 1, 101}, 0, 0, false, UINT64_C(0xc71cb7efe6df4802)},
        {{15, 4, 203, 1}, 0, 0, false, UINT64_C(0x1562f95eee06557a)},
        {{W, 0, 1, 10}, 0, 0, false, UINT64_C(0xd451488db207a7d2)},
    };
    const size_t bytes = (size_t)STRIDE * H;
    const size_t work = (size_t)W * UI_HEADER_BG_ACTIVE_HEIGHT;
    uint8_t *original = malloc(bytes), *expected = malloc(bytes), *physical = malloc(bytes);
    uint8_t *bg = malloc(bytes), *a = malloc(work), *b = malloc(work), *bits = malloc((work + 7) / 8);
    assert(original && expected && physical && bg && a && b && bits);
    memset(original, 0xff, bytes);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            packed_set(bg, STRIDE, x, y, (x * 13 + y * 7 + ((x ^ (y * 3)) >> 3)) & 15);
            if ((x % 73 < 6 && y % 31 < 11) || (x * 17 + y * 5) % 317 == 0)
                packed_set(original, STRIDE, x, y, (x + y) % 15);
        }
    }
    const ui_header_bg_protect_t protect = {
        .has_circle = true, .circle_cx = 616, .circle_cy = 100, .circle_r = 30,
        .rect_count = 3, .rects = {{-7, 11, 24, 33}, {379, 99, 61, 52}, {492, 139, 23, 28}},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const ui_header_bg_protect_t *extra = cases[i].protect ? &protect : NULL;
        memcpy(expected, original, bytes);
        ui_header_bg_composite_packed_fade(expected, W, H, bg, cases[i].area, extra,
                                           cases[i].bottom, cases[i].fade, a, b, bits);
        assert(raster_hash(expected, bytes) == cases[i].reference);
        for (int r = EPD_ROT_LANDSCAPE; r <= EPD_ROT_INVERTED_PORTRAIT; ++r) {
            enum EpdRotation rotation = (enum EpdRotation)r;
            int pw = (r & 1) ? H : W, ph = (r & 1) ? W : H;
            memset(physical, 0xff, bytes);
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    size_t px = physical_pixel(x, y, pw, ph, rotation);
                    unsigned ink = 15u - packed_get(original, STRIDE, x, y);
                    physical[px / 2] &= (uint8_t)~(ink << ((px & 1u) * 4));
                }
            }
            ui_header_bg_composite_epd_fade(physical, pw, ph, rotation, bg, cases[i].area, extra,
                                            cases[i].bottom, cases[i].fade, a, b, bits);
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    size_t px = physical_pixel(x, y, pw, ph, rotation);
                    unsigned nib = (physical[px / 2] >> ((px & 1u) * 4)) & 15u;
                    assert(nib == packed_get(expected, STRIDE, x, y));
                }
            }
        }
    }
    free(original); free(expected); free(physical); free(bg); free(a); free(b); free(bits);
}

static void test_header_tone_packing(void) {
    const int W = 8, H = 8, stride = W / 2;
    uint8_t gray[64];
    uint8_t packed[32];

    // 1. 纯黑/纯白端点不变
    memset(gray, 0, sizeof(gray));
    ui_header_bg_pack_gray8(gray, W, H, packed);
    for (int i = 0; i < 32; ++i) assert(packed[i] == 0x00);

    memset(gray, 255, sizeof(gray));
    ui_header_bg_pack_gray8(gray, W, H, packed);
    for (int i = 0; i < 32; ++i) assert(packed[i] == 0xFF);

    // 2. 浅灰/中浅灰（187=11*17, 204=12*17, 221=13*17）应明显压深并保留 4x4 有序抖动
    const uint8_t samples[3] = {187, 204, 221};
    for (int s = 0; s < 3; ++s) {
        memset(gray, samples[s], sizeof(gray));
        ui_header_bg_pack_gray8(gray, W, H, packed);
        unsigned sum = 0;
        uint8_t lo = 15, hi = 0;
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                uint8_t nib = packed_get(packed, stride, x, y);
                sum += nib;
                if (nib < lo) lo = nib;
                if (nib > hi) hi = nib;
            }
        }
        unsigned linear_sum = (unsigned)(samples[s] / 17u) * 64u;
        assert(sum + 64u <= linear_sum); // 平均压深至少 1 个物理灰阶
        assert(hi - lo <= 1u);           // 有序抖动只跨越相邻两个物理灰阶
    }

    // 3. 暗部（17=1*17）不糊成纯黑
    memset(gray, 17, sizeof(gray));
    ui_header_bg_pack_gray8(gray, W, H, packed);
    unsigned dark_sum = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            dark_sum += packed_get(packed, stride, x, y);
    assert(dark_sum >= 56u);
}

int main(void) {
    test_personal();
    test_solar_term_calendar();
    test_model_and_manifest();
    test_header_compositor();
    test_header_tone_packing();
    test_header_pixel_equivalence();
    puts("theme_bg: PASS (24 solar terms calendar, model/manifest/PNG validation, tone packing, bit-exact halo and EPD rotations)");
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="theme-bg-test-") as directory:
    tmp = Path(directory)
    src = tmp / "test.c"
    bin_path = tmp / "test"
    # 用真实底栏缓存和绘制逻辑，替换硬件输入。/ Exercise real navigation caching and painting with host inputs.
    nav = (ROOT / 'main/ui/ui_nav_bg.c').read_text()
    nav = nav[nav.index('enum { W = THEME_BG_WIDTH'):]
    stub = r'''
#include "ui_nav_bg.h"
#include "ui_nav_layout.h"
#define UI_LOCK_WIDTH 684
#define UI_LOCK_HEIGHT 1216
#define heap_caps_malloc(bytes, caps) malloc(bytes)
#define strlcpy(dst, src, n) snprintf(dst,n,"%s",src)
static int reads;
static unsigned gen = 1;
static uint32_t theme_bg_asset_generation(void) { return gen; }
static char nav_ref[THEME_BG_NAV_REF_MAX] = "mist_ferry";
static const char *app_settings_nav_item(void) { return nav_ref; }
static bool theme_bg_nav_path(const char *key, char *path, size_t cap) {
    snprintf(path, cap, "%s", key);
    return strcmp(key, "missing") != 0;
}
static bool book_image_file_grayscale(const char *path, bool crop, int w, int h, uint8_t *gray) {
    assert(crop && w == 684 && h == 104);
    ++reads;
    memset(gray, 0, w*h);
    return strcmp(path,"bad") != 0;
}
static void epd_draw_pixel(int x, int y, uint8_t g, uint8_t *fb) {
    assert(x >= 0 && x < 684 && y >= 0 && y < 1216);
    fb[y*684+x] = g;
}
static void test_nav_cache(void) {
    static uint8_t fb[684*1216];
    ui_nav_bg_sync();
    ui_nav_bg_sync();
    assert(reads == 1 && ui_nav_bg_draw(fb, 0, 0, UI_NAV_TOP, 684));
    assert(fb[1164*684+85] == 221 && fb[1164*684+171] == 0);
    assert(ui_nav_bg_preview(4,"mist_ferry") && ui_nav_bg_draw(fb,4,52,376,580));
    assert(!ui_nav_bg_preview(5,"bad") && !ui_nav_bg_preview(4,"missing"));
    assert(!ui_nav_bg_draw(fb,4,52,376,580) && !ui_nav_bg_preview(4,"bad"));
    assert(reads == 3);
    ++gen;
    ui_nav_bg_sync();
    assert(reads == 4);
    ui_nav_bg_release();
    assert(!ui_nav_bg_draw(fb,0,0,UI_NAV_TOP,684));
}
'''
    # 对实际上传回调替换硬件和 NVS，读写真实临时目录。/ Run actual callbacks with fake hardware and NVS, using real files.
    service = (ROOT / "main/services/theme_bg_service.c").read_text()
    album = r'''
#include <stdatomic.h>
#include "theme_bg_service.h"
static theme_bg_status_t s_status;
static atomic_uint s_asset_gen;
static custom_bg_album_t s_albums[2];
static bool s_album_ready[2], fail_setting;
static theme_bg_mode_t selection = THEME_BG_MODE_OFF;
static char fixed_key[THEME_BG_CODE_MAX];
#define mm_alloc(owner,pool,n,x,y) malloc(n)
#define ui_tr(s) (s)
#define mm_free free
static void lock_take(void) {}
static void lock_give(void) {}
static uint32_t esp_random(void) { static unsigned n; return ++n; }
static bool book_image_grayscale(const uint8_t *data, size_t len, bool crop, int w, int h, uint8_t *dst) {
    return data && len && crop && w == 684 && (h == 200 || h == 104) && dst;
}
static bool app_settings_set_nav_item(const char *key) { strcpy(nav_ref,key); return true; }
int32_t theme_bg_current_local_day(void) { return 1; }
const char *theme_bg_active_pack_code(void) { return THEME_BG_PERSONAL; }
const char *theme_bg_active_fixed_key(void) { return fixed_key; }
theme_bg_mode_t theme_bg_mode(void) { return selection; }
bool theme_bg_select(const char *code, theme_bg_mode_t mode, const char *key) {
    assert(!strcmp(code, THEME_BG_PERSONAL));
    if (fail_setting) return false;
    selection = mode; strcpy(fixed_key, key); return true;
}
static bool count_active(void *ctx, const char *id, const char *name, bool active) {
    assert(strlen(id) == 16 && *name);
    ((unsigned *)ctx)[active]++;
    return true;
}
static void test_callbacks(void) {
    uint8_t data[262144];
    char id[2][17], path[160];
    for (int nav = 0; nav <= 1; nav++) {
        FILE *fp = fopen(nav ? CUSTOM_BG_ROOT "/nav.png" : CUSTOM_BG_ROOT "/sample.png", "rb");
        assert(fp);
        size_t n = fread(data, 1, sizeof(data), fp);
        fclose(fp);
        assert(theme_bg_personal_upload(!nav, "wrong", data, n, true) == 400);
        assert(theme_bg_personal_upload(nav, "保存", data, n, false) == 200);
        assert(!strcmp(nav_ref, "mist_ferry") && (nav || selection == THEME_BG_MODE_OFF));
        if (!nav) {
            fail_setting = true;
            assert(theme_bg_personal_upload(false, "未启用", data, n, true) == 202);
            assert(selection == THEME_BG_MODE_OFF && s_albums[0].count == 2);
            fail_setting = false;
        }
        assert(theme_bg_personal_upload(nav, "立即使用", data, n, true) == 200);
        unsigned counts[2] = {0};
        assert(theme_bg_personal_list(nav, count_active, counts) == 200);
        assert(counts[0] == 2u - nav && counts[1] == 1);
        strcpy(id[nav],s_albums[nav].entries[counts[0]].id);
        assert(theme_bg_personal_path(nav,id[nav],path,sizeof(path)));
        assert(!theme_bg_personal_path(!nav,id[nav],path,sizeof(path)));
    }
    assert(theme_bg_personal_delete(true, id[1]) == 200 && !*nav_ref);
    assert(theme_bg_personal_delete(true, id[1]) == 404);
    assert(selection == THEME_BG_MODE_FIXED && !strcmp(id[0], fixed_key));
    assert(theme_bg_personal_delete(false, id[0]) == 200 && selection == THEME_BG_MODE_OFF);
    selection = THEME_BG_MODE_AUTO;
    for (int i = 1; i >= 0; i--) {
        assert(selection == THEME_BG_MODE_AUTO);
        strcpy(id[0], s_albums[0].entries[i].id);
        assert(theme_bg_personal_delete(false, id[0]) == 200);
    }
    assert(selection == THEME_BG_MODE_OFF && !s_albums[0].count);
    strcpy(id[1], s_albums[1].entries[0].id);
    assert(theme_bg_personal_delete(true, id[1]) == 200);
}
'''
    album += service[service.index('static bool refresh_albums(void) {'):service.index('static void scan_local_files(void) {')]
    album += service[service.index('static void album_view('):service.index('void theme_bg_get_catalog(')]
    album += service[service.index('static void publish_album('):]
    src.write_text(UNIT.replace('int main(void) {',stub + nav + album + '\nint main(void) {\n    test_nav_cache(); test_callbacks();'))
    # 复用实际旋转枚举，宿主只替换几何类型。/ Reuse the real rotation enum; only stub the geometry type.
    epdiy = (ROOT / "components/epdiy/src/epdiy.h").read_text()
    rotation = epdiy[epdiy.index("enum EpdRotation {"):].split("};", 1)[0] + "};"
    (tmp / "epdiy.h").write_text("#pragma once\ntypedef struct { int x, y, width, height; } EpdRect;\n" + rotation + "\n")
    # 生成标准灰度样本。/ Generate a standard grayscale fixture.
    from PIL import Image
    Image.new("L", (684, 200), 123).save(tmp / "sample.png")
    Image.new("L", (684, 104), 123).save(tmp / "nav.png")
    cjson_obj = tmp / "cJSON.o"
    subprocess.run([
        "cc", "-std=c11", "-Wno-deprecated-declarations", "-fsanitize=address,undefined",
        "-c", str(ROOT / "managed_components/espressif__cjson/cJSON/cJSON.c"), "-o", str(cjson_obj),
    ], cwd=ROOT, check=True)
    subprocess.run([
        "cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        "-DUI_HEADER_BG_HOST_ONLY=1",
        f"-I{tmp}", "-Imain", "-Imain/time", "-Imain/services", "-Imain/ui",
        "-Imanaged_components/espressif__cjson/cJSON",
        str(src),
        str(ROOT / "main/time/device_zone.c"), str(ROOT / "main/time/calendar.c"),
        '-DCUSTOM_BG_ROOT="' + str(tmp) + '"',
        str(ROOT / "main/services/custom_bg_store.c"),
        str(ROOT / "main/services/theme_bg_model.c"),
        str(ROOT / "main/ui/ui_image_dither.c"),
        str(ROOT / "main/ui/ui_header_bg.c"),
        str(cjson_obj),
        "-lm", "-lz",
        "-o", str(bin_path),
    ], cwd=ROOT, check=True)
    subprocess.run([str(bin_path)], cwd=ROOT, check=True)
