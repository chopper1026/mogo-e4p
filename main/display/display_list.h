/* 中文：滑动列表借用显示缓冲绘制可见窗口。
 * English: Paint a scrolling viewport in borrowed display storage.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "display_refresh.h"

#ifdef __cplusplus
extern "C" {
#endif

/// keep.height 非零时只需画重叠区以外的视口；否则绘制完整视口。/ Paint only outside a nonempty kept overlap; otherwise paint the whole viewport.
typedef void (*display_list_painter_t)(uint8_t *fb, EpdRect keep, const void *arg);
/// 复用可信黑白基准的平移重叠区，分别保留逻辑顶、底重画保护带；重叠不足时全画。不扫描、不分配。
/// Shift trusted binary overlap with separate logical top/bottom repaint guards; paint fully if overlap is too small. No scan or allocation.
bool display_list_paint(EpdiyHighlevelState *hl, EpdRect viewport, display_list_painter_t paint,
                        const void *arg, bool binary, int delta, int edge_top, int edge_bottom);

/// 短 DU 差分预览或 GL16 全像素定稿；驱动与回写不越过视口。/ Present a short DU diff or full-pixel GL16 settle with exact viewport drive and commit.
/// preview_scanned 可选；仅成功的实际 DU 扫描置真。/ Optional preview_scanned is true only after a successful actual DU scan.
enum EpdDrawError display_list_refresh(EpdiyHighlevelState *hl, EpdRect viewport, bool preview,
                                      bool *preview_scanned);

/// 离页或整页重画时丢弃残影历史；与列表绘制同一任务调用。/ Drop ghost history on exit or full repaint; call on the list's rendering task.
void display_list_ghost_reset(void);

/// 仅成功 DU 预览结束时使用；释放显示锁并保留原空闲关断。/ End a successful DU group, releasing the display lock and keeping the original idle cutoff.
void display_list_present_end_idle(bool held);

#ifdef __cplusplus
}
#endif
