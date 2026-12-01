/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：轻量 TTF 字体名称预览抽字与有界 PSRAM 缓存，不破坏活动字体槽及字形缓存。
 * English: Lightweight TTF name-preview subset rasterizer and bounded PSRAM cache without touching active font slots or glyph caches.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// 在绘制前准备指定字体的名称预览位图（缓存命中时不读卡）；返回是否已有可绘制的预览位图。
/// Prepare a cached name-preview bitmap before render() (zero card I/O on hit); returns whether a drawable preview is ready.
bool ttf_font_preview_prepare(const char *path, const char *label,
                              int max_px, int max_width, int max_height);

/// 纯绘制：从缓存取出已准备的 4bpp 预览位图并居中画到白底帧缓冲（绝不读卡或分配）。
/// Pure draw: blit a prepared 4bpp preview bitmap centered onto a white framebuffer without card I/O or allocation.
bool ttf_font_preview_draw_cached(uint8_t *fb, int cx, int cy,
                                  const char *path, const char *label,
                                  int max_px, int max_width, int max_height);

/// 释放全部预览位图缓存，返回回收字节数。/ Release all cached preview bitmaps and return reclaimed bytes.
size_t ttf_font_preview_cache_clear(void);

/// 盘点预览缓存持有的唯一堆分配；回调不得修改或分配。
/// Visit unique heap allocations owned by the preview cache; callbacks must not mutate or allocate.
void ttf_font_preview_visit_allocations(void (*visit)(void *context, const void *allocation),
                                        void *context);
