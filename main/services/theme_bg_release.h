#pragma once

#include "theme_bg_model.h"

#define THEME_RELEASE_ROOT "/api/v2/theme-releases/"
#define THEME_RELEASE_INDEX THEME_RELEASE_ROOT "index"
#define THEME_RELEASE_OBJECT THEME_RELEASE_ROOT "objects/"
#define THEME_RELEASE_LIMIT 4096u

typedef struct {
    uint64_t version;         ///< 签名版本。/ Signed version.
    int64_t issued, expires;  ///< 签发与截止 UTC 秒。/ Issue and expiry in UTC seconds.
    char catalog[65];         ///< 目录摘要。/ Catalog digest.
    unsigned count;           ///< 系列数量。/ Pack count.
    struct {
        char code[THEME_BG_CODE_MAX];  ///< 系列标识。/ Pack identifier.
        char digest[65];               ///< 清单摘要。/ Manifest digest.
    } packs[THEME_BG_MAX_PACKS];       ///< 签名清单引用。/ Signed manifest references.
} theme_bg_release_t;

/// 验证索引签名、结构及有效期，不写存储。/ Verify index signature, schema and lifetime without writing storage.
bool theme_bg_release_verify(
    const char* wire, size_t length, const char* key_hex, int64_t now, theme_bg_release_t* out);
/// 接受版本前持久化单调水位。/ Persist the monotonic floor before accepting a version.
bool theme_bg_release_accept(uint64_t version);
/// 查找指定清单或目录的签名摘要。/ Find the signed manifest or catalog digest.
const char* theme_bg_release_digest(const theme_bg_release_t* release, const char* pack);
/// 验证原始字节，不重新序列化 JSON。/ Check exact bytes without reserializing JSON.
bool theme_bg_release_hash_matches(const char* body, const char* hex);

#define WEATHER_RELEASE_ROOT "/api/v2/weather-background-releases/"
#define WEATHER_RELEASE_INDEX WEATHER_RELEASE_ROOT "index"
#define WEATHER_RELEASE_OBJECT WEATHER_RELEASE_ROOT "objects/"
#define WEATHER_RELEASE_LIMIT 4096u

typedef struct {
    uint64_t version;         ///< 签名版本，不与主题共享水位。/ Signed version, separate from themes.
    int64_t expires;          ///< 截止 UTC 秒。/ Expiry in UTC seconds.
    char manifest[65];       ///< 天气清单摘要。/ Weather manifest digest.
} weather_bg_release_t;

/// 仅接受天气背景协议，验证签名与有效期。/ Verify signature and lifetime only for weather background releases.
bool weather_bg_release_verify(const char* wire, size_t length, const char* key_hex,
                               int64_t now, weather_bg_release_t* out);
/// 持久化天气签名版本的独立水位。/ Persist the independent weather release floor.
bool weather_bg_release_accept(uint64_t version);

#define NAV_RELEASE_ROOT "/api/v2/nav-background-releases/"
#define NAV_RELEASE_INDEX NAV_RELEASE_ROOT "index"
#define NAV_RELEASE_OBJECT NAV_RELEASE_ROOT "objects/"
#define NAV_RELEASE_LIMIT 4096u

/// 仅接受菜单栏背景协议，验证签名、结构与有效期（允许 0–12 套系列）。
/// Verify signature, schema and lifetime only for nav background releases (0–12 packs).
bool nav_bg_release_verify(
    const char* wire, size_t length, const char* key_hex, int64_t now, theme_bg_release_t* out);
/// 持久化菜单栏签名版本的独立水位。/ Persist the independent nav release floor.
bool nav_bg_release_accept(uint64_t version);
