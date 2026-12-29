/*
 * 中文：按需还原静态图块的原始行程编码。一次只允许一个同步绘制回调。
 * English: Restore the exact encoded runs of one static art block for a synchronous paint callback.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    UI_ART_CLOCK, ///< 锁屏数字和冒号 / Clock digits and colon
    UI_ART_SETUP, ///< 三语引导字体样张 / Localized setup specimens
    UI_ART_NAV,   ///< 导航装饰图块 / Navigation art tiles
} ui_art_kind_t;

/// 数据仅在本次回调期间有效，回调不得保存指针。/ The data pointer is valid only inside the callback.
typedef bool (*ui_art_paint_fn)(const uint8_t *data, size_t bytes, void *ctx);

/// 解压并绘制单块，忙、损坏或绘制失败返回 false。/ Paint one block, returning false on contention, corruption or drawing failure.
bool ui_packed_art_paint(ui_art_kind_t kind, unsigned index, ui_art_paint_fn paint, void *ctx);
