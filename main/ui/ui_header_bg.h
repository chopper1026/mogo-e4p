/*
 * SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * 中文：四个主页面共用的顶部二十四节气主题背景缓存与前景护边合成器。
 * English: Shared 24-solar-term header background cache and foreground-halo compositor for the four main root pages.
 *
 * 冻结：ui_header_bg_apply() 属于纯绘制路径，绝不访问 TF 卡、网络或动态分配内存；
 * 解码、加载与缓存切换仅发生在 ui_header_bg_sync() / ui_header_bg_poll() 中。
 * Frozen: ui_header_bg_apply() is pure painting and never touches TF, network or heap;
 * decoding and cache swaps happen only inside ui_header_bg_sync() / ui_header_bg_poll().
 */
#pragma once

#include "epdiy.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UI_HEADER_BG_WIDTH 684
#define UI_HEADER_BG_HEIGHT 200
#define UI_HEADER_BG_ACTIVE_HEIGHT 200
#define UI_HEADER_BG_FADE_HOME_PX 80
#define UI_HEADER_BG_FADE_OTHER_PX 40
#define UI_HEADER_BG_MAX_RECTS 8

/// 需要保持内部纯白、不被背景透入的前景保护几何（如首页圆形头像、连续阅读空心书脊）。
/// Extra foreground protection geometry kept clean of background art (e.g. Home avatar circle and streak spines).
typedef struct {
    bool has_circle;
    int circle_cx;
    int circle_cy;
    int circle_r;
    unsigned rect_count;
    EpdRect rects[UI_HEADER_BG_MAX_RECTS];
} ui_header_bg_protect_t;

/// 非绘制阶段加载或释放一格个人缩略图。/ Load or release one personal thumbnail outside painting.
bool ui_header_bg_thumbnail(unsigned slot, const char *id);
/// 仅绘制已缓存的缩略图。/ Paint only the cached thumbnail.
bool ui_header_bg_draw_thumbnail(uint8_t *fb, unsigned slot, int x, int y);

/// 按当前设置、节气日历与本地缓存同步常驻背景缓冲；仅在 on_enter / on_media_ready / tick 中调用。
/// Sync the resident 4bpp header cache against settings, calendar term and TF files; call outside render().
void ui_header_bg_sync(void);

/// 轮询配置或节气日历是否变化；若有变化则同步缓存并返回 true 提示页面重绘。
/// Poll for setting/asset/solar-term changes; syncs cache and returns true when the header changed.
bool ui_header_bg_poll(void);

/// 释放常驻背景与工作缓冲（失卡或低内存清理时调用，不访问 TF）。
/// Release resident header pixels and scratch buffers (call on media loss; never touches TF).
void ui_header_bg_release(void);

/// 当前是否有已就绪且可绘制的题头背景。/ Whether an active header background is ready to paint.
bool ui_header_bg_active(void);

/// 当前常驻背景对应的节气序号（0..23），无活动背景返回 -1。/ Active loaded solar term index (0..23), or -1.
int ui_header_bg_loaded_term(void);

/// 纯绘制合成：将已加载的题头背景以柔和白边保护合成到指定区域（前景墨迹与保护区原样保留）。
/// Pure render composite: blend loaded header art behind foreground ink inside area with soft white halo protection.
void ui_header_bg_apply(uint8_t *fb, EpdRect area, const ui_header_bg_protect_t *protect);

/// 纯绘制合成（带实时底缘余弦缓出）：按全局纵坐标 y 在 [fade_bottom_y - fade_px, fade_bottom_y) 施加 4x4 有序抖动缓出，
/// 保证全屏重绘与局部刷新像素完全一致。
/// Pure render composite with runtime bottom cosine fade over [fade_bottom_y - fade_px, fade_bottom_y) using
/// position-invariant 4x4 Bayer dithering so partial redraws match full renders bit-for-bit.
void ui_header_bg_apply_fade(uint8_t *fb, EpdRect area, const ui_header_bg_protect_t *protect,
                             int fade_bottom_y, int fade_px);

/// 纯绘制实时缩略预览：直接从常驻 4bpp 缓冲缩放绘制到圆角预览窗并施加底缘余弦淡出（零读卡、零分配）。
/// Pure render live thumbnail: downscale resident 4bpp header cache into rounded dest rect with bottom fade (no I/O or alloc).
bool ui_header_bg_draw_preview(uint8_t *fb, EpdRect dest, int radius, int fade_px);

/// 宿主可测试的无硬件 8 位灰度打包函数：复用 E0470 壁纸色调曲线压深浅灰层次并做 4x4 有序抖动，保持纯黑/纯白不变。
/// Host-testable 8-bit grayscale packer: applies E0470 wallpaper tone compensation and 4x4 Bayer dithering while preserving 0/255.
void ui_header_bg_pack_gray8(const uint8_t *gray, int width, int height, uint8_t *packed);

/// 宿主可测试的无硬件核心合成函数（输入/输出均为逻辑坐标线性 4bpp 像素，高半字节在偶像素、低半字节在奇像素）。
/// Host-testable pure compositor kernel operating on logical 4bpp packed pixel buffers (even pixel in high nibble).
void ui_header_bg_composite_packed(
    uint8_t *fg_packed,
    int width,
    int height,
    const uint8_t *bg_packed,
    EpdRect area,
    const ui_header_bg_protect_t *protect,
    uint8_t *work_a,
    uint8_t *work_b,
    uint8_t *region_bits
);

/// 带实时底缘余弦缓出的无硬件核心合成函数。/ Host-testable compositor kernel with runtime bottom cosine fade.
void ui_header_bg_composite_packed_fade(
    uint8_t *fg_packed,
    int width,
    int height,
    const uint8_t *bg_packed,
    EpdRect area,
    const ui_header_bg_protect_t *protect,
    int fade_bottom_y,
    int fade_px,
    uint8_t *work_a,
    uint8_t *work_b,
    uint8_t *region_bits
);

/// 同一合成器的面板入口；以逻辑坐标裁剪，对物理线性 4bpp 缓冲按旋转原位合成，偶像素在低半字节。
/// The same compositor for EPD buffers: clips in logical coordinates, rotates in place, and packs even pixels in the low nibble.
void ui_header_bg_composite_epd_fade(
    uint8_t *fb, int physical_width, int physical_height, enum EpdRotation rotation, const uint8_t *bg_packed,
    EpdRect area, const ui_header_bg_protect_t *protect, int fade_bottom_y, int fade_px,
    uint8_t *work_a, uint8_t *work_b, uint8_t *region_bits
);

#ifdef __cplusplus
}
#endif
