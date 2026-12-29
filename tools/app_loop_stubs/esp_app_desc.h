// 主循环宿主夹具中的已启动镜像。/ Running image for the host loop fixture.
#pragma once
typedef struct { char version[32], date[16]; } esp_app_desc_t;
static inline const esp_app_desc_t *esp_app_get_description(void) {
    static const esp_app_desc_t desc = { "1.0.0", "Dec 29 2026" };
    return &desc;
}
