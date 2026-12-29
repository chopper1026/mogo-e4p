// 介质回位时允许查询升级记录，不访问宿主文件系统。/ Card remount may check upgrade history without touching host files.
#pragma once
#include <stddef.h>
#include <stdbool.h>
typedef struct { bool valid; } ota_history_t;
static inline bool ota_history_format_build_date(const char *date, char *out, size_t cap) {
    (void)date;
    if (cap) out[0] = 0;
    return false;
}
static inline bool ota_history_load(const char *version, const char *date, ota_history_t *out) {
    (void)version;
    (void)date;
    (void)out;
    return false;
}
