// 菜单栏下载图与当前页预览共用解码和灰阶映射。/ Shared decode and tone mapping for the footer and its previews.
#include "ui_nav_bg.h"
#include "ui_header_bg.h"
#include "ui_kit.h"
#include "ui_nav_layout.h"
#include "theme_bg_service.h"
#include "settings.h"
#include "esp_heap_caps.h"
#include "image_decode.h"
#include <stdlib.h>
#include <string.h>

enum { W = THEME_BG_WIDTH, H = THEME_BG_NAV_HEIGHT };
_Static_assert(W == UI_LOCK_WIDTH && H == UI_LOCK_HEIGHT - UI_NAV_TOP, "menu art geometry");

static struct {
    uint8_t *pixels;
    char key[THEME_BG_NAV_REF_MAX];
    uint32_t generation;
} cache[1 + UI_NAV_BG_PREVIEWS];

static bool load(unsigned slot, const char *key) {
    uint32_t generation = theme_bg_asset_generation();
    if (key && *key && cache[slot].pixels && cache[slot].generation == generation &&
        !strcmp(cache[slot].key, key)) return true;

    free(cache[slot].pixels);
    cache[slot].pixels = NULL;
    char path[160];
    if (!key || !*key || !theme_bg_nav_path(key, path, sizeof(path))) return false;

    uint8_t *gray = heap_caps_malloc(W * H, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!gray) return false;
    if (book_image_file_grayscale(path, true, W, H, gray)) {
        cache[slot].pixels = heap_caps_malloc(W * H / 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (cache[slot].pixels) {
            ui_header_bg_pack_gray8(gray, W, H, cache[slot].pixels);
            strlcpy(cache[slot].key, key, sizeof(cache[slot].key));
            cache[slot].generation = generation;
        }
    }
    free(gray);
    return cache[slot].pixels != NULL;
}

void ui_nav_bg_sync(void) {
    (void)load(0, app_settings_nav_item());
}

bool ui_nav_bg_preview(unsigned slot, const char *key) {
    return slot && slot <= UI_NAV_BG_PREVIEWS && load(slot, key);
}

void ui_nav_bg_release(void) {
    for (unsigned i = 0; i <= UI_NAV_BG_PREVIEWS; ++i) (void)load(i, NULL);
}

bool ui_nav_bg_draw(uint8_t *fb, unsigned slot, int x, int y, int width) {
    if (!fb || slot > UI_NAV_BG_PREVIEWS || !cache[slot].pixels ||
        width <= 0 || width > W || x < 0 || x > W - width) return false;
    int height = (width * H + W / 2) / W;
    if (!height || y < 0 || y > UI_LOCK_HEIGHT - height) return false;
    for (int dy = 0; dy < height; ++dy) {
        int sy = dy * H / height;
        const uint8_t *row = cache[slot].pixels + sy * (W / 2);
        for (int dx = 0; dx < width; ++dx) {
            int sx = dx * W / width;
            uint8_t g = (row[sx / 2] >> ((sx & 1) ? 0 : 4)) & 15;
            // 图标下方提亮，向外过渡 10 像素。/ Lift dark strokes under icons with a 10px transition.
            int rx = abs(sx % (W / 4) - W / 8), ry = abs(sy - H / 2);
            int d = rx > ry ? rx : ry;
            if (d < 34 && g < 13) g += (13 - g) * (d <= 24 ? 10 : 34 - d) / 10;
            if (g < 15) epd_draw_pixel(x + dx, y + dy, g * 17, fb);
        }
    }
    return true;
}
