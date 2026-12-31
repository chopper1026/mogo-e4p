/*
 * SPDX-License-Identifier: Apache-2.0
 * 图片灰阶和黑白有序抖动；封面快刷不再人为掺白，以免纯黑发灰。
 * Ordered image dithering to gray or BW; fast covers no longer lift black with white dots.
 */
#include "ui_image_dither.h"
#include <stdlib.h>

uint8_t ui_image_dither_gray(uint8_t gray, int x, int y) {
    static const uint8_t bayer4[4][4] = {
        { 0,  8,  2, 10},
        {12,  4, 14,  6},
        { 3, 11,  1,  9},
        {15,  7, 13,  5},
    };
    const unsigned base = gray / 17u;
    if (base >= 15u) return 0xff;
    const unsigned remainder = gray - base * 17u;
    const unsigned threshold = bayer4[(unsigned)y & 3u][(unsigned)x & 3u];
    const unsigned bump = remainder * 16u > threshold * 17u ? 1u : 0u;
    return (uint8_t)((base + bump) * 17u);
}

uint8_t ui_image_dither_bw(uint8_t gray, int x, int y) {
    static const uint8_t bayer4[4][4] = {
        {0,8,2,10}, {12,4,14,6}, {3,11,1,9}, {15,7,13,5},
    };
    if (gray == 0) return 0;
    if (gray == 255) return 255;
    return gray > bayer4[(unsigned)y & 3u][(unsigned)x & 3u] * 16u + 8u ? 255 : 0;
}

uint8_t ui_image_dither_acrylic_bw(uint8_t gray, int x, int y) {
    // 用户要求规则细棋盘格：8×8有序阈值，中间灰每像素黑白交替，其余灰度有序增减密度。
    // User requests a fine regular checkerboard: 8x8 ordered thresholds alternate single pixels at midgray and vary density in order at other grays.
    // 固定绝对坐标相位，无逐帧随机变化，无运行时缓存；黑白端点原样保留。
    // Anchor the phase to absolute coordinates, with no per-frame randomness or runtime cache; preserve black/white endpoints.
    static const uint8_t thresholds[8][8] = {
        { 0,32, 8,40, 2,34,10,42},
        {48,16,56,24,50,18,58,26},
        {12,44, 4,36,14,46, 6,38},
        {60,28,52,20,62,30,54,22},
        { 3,35,11,43, 1,33, 9,41},
        {51,19,59,27,49,17,57,25},
        {15,47, 7,39,13,45, 5,37},
        {63,31,55,23,61,29,53,21},
    };
    if (gray == 0 || gray == 255) return gray;
    const unsigned threshold = thresholds[(unsigned)y & 7u][(unsigned)x & 7u];
    return gray * 128u > (threshold * 2u + 1u) * 255u ? 255 : 0;
}

void ui_image_dither_detail(uint8_t *gray, unsigned width, unsigned height) {
    if (!gray || !width || !height || width > 8192 || height > 8192) return;
    const unsigned stride = width + 2;
    int16_t *rows = calloc(2 * stride, sizeof(*rows));
    if (!rows) return;
    // 每行交替方向，减少规则网点。整张源图只处理一次，移窗时纹理跟随原像素。
    // Alternate direction to avoid a repeating screen. Process once so texture follows the source when panning.
    for (unsigned y = 0; y < height; ++y) {
        int16_t *cur = rows + (y & 1u) * stride + 1;
        int16_t *next = rows + ((y+1) & 1u) * stride + 1;
        cur[-1] = cur[width] = next[-1] = next[width] = 0;
        int step = (y & 1u) ? -1 : 1;
        uint8_t *row = gray + (size_t)y * width;
        for (int x = step > 0 ? 0 : (int)width-1; x >= 0 && x < (int)width; x += step) {
            const int v = row[x]*16 + cur[x];
            cur[x] = 0;
            const int level = v < 0 ? 0 : v > 4080 ? 255 : ((v+136)/272)*17;
            const int error = v - level*16;
            row[x] = (uint8_t)level;
            cur[x+step] += (int16_t)(error*7/16);
            next[x-step] += (int16_t)(error*3/16);
            next[x] += (int16_t)(error*5/16);
            next[x+step] += (int16_t)(error/16);
        }
    }
    free(rows);
}
