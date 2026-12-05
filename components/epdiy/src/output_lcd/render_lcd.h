#pragma once

#include "../output_common/render_context.h"

/// 推送一相固定像素，并报告未完成的扫描。/ Push a constant-pixel phase and report an incomplete scan.
enum EpdDrawError epd_push_pixels_lcd(RenderContext_t* ctx, short time, int color);

/**
 * Do a full update cycle with a configured context.
 */
void lcd_do_update(RenderContext_t* ctx);

/**
 * Worker thread for output calculation.
 * In LCD mode, both threads do the same thing.
 */
void lcd_calculate_frame(RenderContext_t* ctx, int thread_id);
