/* SPDX-License-Identifier: Apache-2.0
 * 高层显示边界声明。/ High-level display boundary declarations.
 */
#pragma once
#include <stdbool.h>
#include "epdiy.h"
/* 与 components/epdiy/src/epd_highlevel.h 保持一致：display.c 的分配遍历会访问
 * difference_fb / dirty_lines / dirty_columns，缺字段会让宿主套件编译不过。
 * Keep this in step with components/epdiy/src/epd_highlevel.h: the allocation walk in display.c
 * touches difference_fb / dirty_lines / dirty_columns, and a missing field breaks the host suites. */
typedef struct EpdiyHighlevelState {
    uint8_t* front_fb;
    uint8_t* back_fb;
    uint8_t* difference_fb;
    bool* dirty_lines;
    uint8_t* dirty_columns;
    const EpdWaveform* waveform;
} EpdiyHighlevelState;
void epd_hl_set_all_white(EpdiyHighlevelState*);
void epd_hl_waveform(EpdiyHighlevelState*, const EpdWaveform*);
enum EpdDrawError epd_hl_update_screen(EpdiyHighlevelState*, enum EpdDrawMode, int);
enum EpdDrawError epd_hl_update_screen_full(EpdiyHighlevelState*, enum EpdDrawMode, int);
enum EpdDrawError epd_hl_update_screen_from_white(EpdiyHighlevelState*, enum EpdDrawMode, int);
enum EpdDrawError epd_hl_update_area(EpdiyHighlevelState*, enum EpdDrawMode, int, EpdRect);
enum EpdDrawError epd_hl_update_area_full(EpdiyHighlevelState*, enum EpdDrawMode, int, EpdRect);
enum EpdDrawError epd_hl_update_area_padded(
    EpdiyHighlevelState*, enum EpdDrawMode, int, EpdRect, int, int);
enum EpdDrawError epd_hl_update_screen_padded(
    EpdiyHighlevelState*, enum EpdDrawMode, int, int, int);
