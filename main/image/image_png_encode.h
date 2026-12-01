/*
 * 中文：纯流式 4-bit 灰度 PNG 编码器，仅依赖 libc 与 zlib，不访问页面、UI 或存储策略。
 * English: Pure streaming 4-bit grayscale PNG encoder depending only on libc and zlib, with no page, UI or storage policy dependencies.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/// 按行提供 4bpp 灰度像素（高四位为左像素、低四位为右像素，0=黑、15=白，长度为 (width + 1) / 2 字节）。
/// Supply one packed 4bpp grayscale row (high nibble left, low nibble right, 0=black, 15=white, (width + 1) / 2 bytes).
typedef bool (*image_png_read_row_fn)(void *context, unsigned y, uint8_t *packed_4bpp_row);

/// 将 width x height 的 4-bit 灰度画面流式压缩并写入 out；不关闭 out。
/// Stream-encode a width x height 4-bit grayscale image to out without closing it.
bool image_png_encode_4bpp(FILE *out, unsigned width, unsigned height,
                           image_png_read_row_fn read_row, void *context);

#ifdef __cplusplus
}
#endif
