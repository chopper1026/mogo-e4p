/*
 * 中文：高清插图专用 JPEG 灰阶解码，在 PSRAM 中还原渐进式 JPEG 的全部扫描。
 * 第三方文件和适配记录见 THIRD_PARTY_NOTICES.md。/ See THIRD_PARTY_NOTICES.md for the vendor file and local changes.
 * English: Full-resolution JPEG grayscale for detail viewing, including all progressive scans in PSRAM.
 */
#include "image_decode.h"
#include "esp_heap_caps.h"
#include <stdlib.h>
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

static void image_jpeg_yield(int row) {
#ifdef ESP_PLATFORM
    if ((row & 63) == 63) vTaskDelay(1);
#else
    (void)row;
#endif
}

// 保留其他阅读资源的余量，任一平面分配失败即交还普通解码。/ Leave reader headroom. Any failed plane returns control to the ordinary decoder.
static void *jpeg_alloc(size_t size) {
    const int caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    if (size > 9u * 1024u * 1024u || heap_caps_get_free_size(caps) < size + 1024u * 1024u) return NULL;
    return heap_caps_malloc(size, caps);
}

#define STBIDEF static __attribute__((unused))
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_THREAD_LOCALS
#define STBI_MAX_DIMENSIONS 8192
#define STBI_MALLOC(n) jpeg_alloc(n)
#define STBI_REALLOC(p,n) heap_caps_realloc(p,n,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define STBI_FREE(p) heap_caps_free(p)
#include "vendor/stb_image.h"

uint8_t *image_jpeg_native(const uint8_t *data, size_t size, unsigned w, unsigned h) {
    int x, y;
    if (!data || !size || size > INT32_MAX || !stbi_info_from_memory(data, (int)size, &x, &y, NULL) ||
        x != (int)w || y != (int)h || (uint64_t)w*h > IMAGE_DETAIL_PIXELS) return NULL;
    uint8_t *gray = stbi_load_from_memory(data, (int)size, &x, &y, NULL, 1);
    if (gray && (x != (int)w || y != (int)h)) {
        stbi_image_free(gray);
        return NULL;
    }
    return gray;
}
