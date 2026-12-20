#pragma once

#include <stdbool.h>
#include <stdint.h>

#define UI_NAV_BG_PREVIEWS 4

/// 非绘制阶段加载当前底图。/ Load the active backdrop outside painting.
void ui_nav_bg_sync(void);
/// 准备当前页缩略图，槽位 1–4，空键释放。/ Prepare preview slots 1–4, releasing on empty keys.
bool ui_nav_bg_preview(unsigned slot, const char *key);
/// 释放当前底图与预览。/ Release active and preview caches.
void ui_nav_bg_release(void);
/// 纯绘制，槽位 0 表示实际底栏。/ Paint only, with slot zero for the real footer.
bool ui_nav_bg_draw(uint8_t *fb, unsigned slot, int x, int y, int width);
