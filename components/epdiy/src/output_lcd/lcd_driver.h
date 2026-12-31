#pragma once

#include "epd_lcd.h"

#include <stdbool.h>
#include <stdint.h>

typedef bool (*line_cb_func_t)(void*, uint8_t*);
/// 帧结束时同步传递扫描故障，供调用方锁存首错时间。/ Pass scan failure at completion to timestamp the first fault.
typedef void (*frame_done_func_t)(void* payload, bool incomplete);

void epd_lcd_frame_done_cb(frame_done_func_t, void* payload);
void epd_lcd_line_source_cb(line_cb_func_t, void* payload);
void epd_lcd_start_frame();

/// 报告并消费帧告警，返回是否有告警；仅在帧完成后、下一帧启动前由任务调用。
/// Report and consume a frame warning; return whether one was present. Task only, between frames.
bool epd_lcd_report_frame_warning(void);
