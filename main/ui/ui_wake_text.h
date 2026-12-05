/* SPDX-License-Identifier: Apache-2.0
 * 中文：恢复提示位图接口；位图像素见 ui_wake_text.c 内的硬编码数组。
 * English: Recovery hint bitmap interface; pixels live in the hardcoded array in ui_wake_text.c.
 */
#pragma once
#include "epdiy.h"

#ifdef __cplusplus
extern "C" {
#endif

/// 返回居中后的提示矩形；面板小于位图时返回 false。/ Returns the centered hint rect; false when the panel is smaller than the bitmap.
bool ui_wake_text_area(EpdRect *area);
/// 把硬编码「恢复中」位图贴到 framebuffer 的居中位置；只做贴图，不推屏。/ Blits the hardcoded recovering bitmap centered into the framebuffer; blit only, no panel push.
bool ui_wake_text_draw(uint8_t *framebuffer);

#ifdef __cplusplus
}
#endif
