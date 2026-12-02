/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "epdiy.h"
// 准备阶段先读TF成品缓存，缺失或失效才解码；内置底纹直接内存生成；绘制不读文件、不分配。
// Preparation loads prepared SD art before decoding misses, or generates built-in patterns in RAM; painting never reads files or allocates.
// 原尺寸4位背景单份最多415872B，正文不重缩放。
// Native-resolution 4-bit wallpaper (<=415872B); no second resident cache or per-page image rescale.
// 正文固定屏幕坐标，纸面白点归一后与预览共用同一份灰度。
// Blended reading backgrounds use fixed screen coordinates; paper is white-point clamped and preview shares the cached tones.
#define UI_READER_BG_BUILTIN_GRID "builtin:grid"
#define UI_READER_BG_BUILTIN_DOTS "builtin:dots"

typedef enum {
    UI_READER_BG_PATTERN_NONE = 0, ///< 非内置底纹 / Not a built-in pattern
    UI_READER_BG_PATTERN_GRID = 1, ///< 原厂方格（24px 点虚线网格） / Factory grid (24px dotted lines)
    UI_READER_BG_PATTERN_DOTS = 2, ///< 原厂点阵（32px 4×4 棋盘点） / Factory dots (32px 4x4 checkered dots)
} ui_reader_bg_pattern_t;

ui_reader_bg_pattern_t ui_reader_background_pattern(const char *path);
/// 原厂方格/点阵单像素求值（0 黑 / 255 白），逻辑尺寸下自适应四向。
/// Evaluate one pixel (0 black / 255 white) of the factory grid or dot pattern for any logical screen size.
uint8_t ui_reader_background_pattern_pixel(ui_reader_bg_pattern_t pattern, int x, int y, int width, int height);
bool ui_reader_background_prepare(const char *path);
void ui_reader_background_release(void);
/// UI 安全边界访问唯一背景缓存；回调不得修改、分配或阻塞。
/// Visit the sole background cache at a UI safety boundary; the callback must not mutate, allocate or block.
void ui_reader_background_visit_allocations(void (*visit)(void *context, const void *allocation), void *context);
void ui_reader_background_paint(uint8_t *fb, EpdRect area, bool blend);
/// 设置页预览绘制：内置底纹按 1:1 物理像素绘制避免缩采样断线，图片按保持比例裁切采样；blend 为真时叠加已有文字。
/// Settings preview painter: paints built-in patterns at 1:1 physical pixels without aliasing and cover-samples photos; blends existing ink when blend is true.
void ui_reader_background_paint_preview(uint8_t *fb, EpdRect area, bool blend);
