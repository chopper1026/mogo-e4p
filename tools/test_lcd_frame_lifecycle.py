#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# 提取真实相位调度函数，模拟 DMA 结束和任务汇合边界。/ Exercise production phase scheduling with mocked DMA and task joins.
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
source_path = Path(sys.argv[1]) if len(sys.argv) > 1 else root / 'components/epdiy/src/output_lcd/render_lcd.c'
source = source_path.read_text()
start = source.index('static void IRAM_ATTR handle_lcd_frame_done(')
end = source.index('__attribute__', start)
production = source[start:end]
harness = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#define IRAM_ATTR
#define NUM_RENDER_THREADS 2
#define EPD_DRAW_EMPTY_LINE_QUEUE 0x400
#define MODE_DIRECT_MODE_PINS 0x1000
#define pdFALSE 0
#define portMAX_DELAY -1
#define portYIELD_FROM_ISR() ((void)0)
typedef int BaseType_t;
typedef void (*frame_done_func_t)(void*);
typedef struct { int current, last; } LineQueue_t;
typedef struct {
 bool frame_ended;
 int mode;
 int lines_consumed, lines_total, error, current_frame, cycle_frames;
 int frame_done, feed_done_smphr[2], feed_tasks[2];
 LineQueue_t line_queues[2];
} RenderContext_t;
static RenderContext_t *active;
static frame_done_func_t done_cb;
static int notifications, joins, phases, warnings, mode, failure;
static void epd_lcd_frame_done_cb(frame_done_func_t cb, void *ctx) {
 done_cb=cb; if (ctx) active=ctx;
}
static void epd_lcd_line_source_cb(void *cb, void *ctx) {(void)cb; (void)ctx;}
static void xSemaphoreGiveFromISR(int sem, int *awoken) {(void)sem; (void)awoken;}
static int direct_edges, normal_edges;
static void epd_set_scan_mode(bool m, bool direct) {
 assert(mode != m);
 if (direct) ++direct_edges; else ++normal_edges;
 mode=m;
}
static int xPortGetCoreID(void) {return 0;}
static void prepare_context_for_next_frame(RenderContext_t *ctx) {
 phases++; joins=0; ctx->lines_consumed=0;
}
static void xTaskNotifyGive(int task) {(void)task; notifications++;}
static void xSemaphoreTake(int sem, int timeout) {
 (void)timeout;
 if (sem == 10) {
  active->lines_consumed = failure == 1 ? 676 : 688;
  if (failure == 2) active->error = EPD_DRAW_EMPTY_LINE_QUEUE;
  active->line_queues[0]=(LineQueue_t){11,12};
  active->line_queues[1]=(LineQueue_t){39,40};
  if (!failure) active->line_queues[0]=active->line_queues[1]=(LineQueue_t){5,5};
  assert(done_cb); done_cb(active);
 } else { joins++; }
}
// 必须在 DMA 完成回调和两个供数任务均退出后报告告警。
// Report warnings only after DMA completion and both feeder tasks have joined.
static void epd_lcd_report_frame_warning(void) {
 assert(mode && active->frame_ended && !done_cb && joins==NUM_RENDER_THREADS);
 assert(warnings+1==phases);
 warnings++;
}
static void lq_reset(LineQueue_t *q) {
 assert(joins==NUM_RENDER_THREADS && warnings==phases); q->current=q->last=0;
}
static void vTaskDelay(int ticks) {(void)ticks;}
'''
tests = r'''
int main(void) {
 for (failure=0; failure<3; failure++) {
  RenderContext_t ctx={.lines_total=688,.cycle_frames=36,.frame_done=10,
   .feed_done_smphr={11,12},.feed_tasks={0,1}};
  notifications=joins=phases=warnings=0;
  lcd_do_update(&ctx);
  assert(mode==0 && !done_cb && warnings==phases);
  if (failure) {
   assert(ctx.error & EPD_DRAW_EMPTY_LINE_QUEUE);
   assert(phases==1 && notifications==2 && joins==2);
   assert(ctx.line_queues[0].current==ctx.line_queues[0].last);
   assert(ctx.line_queues[1].current==ctx.line_queues[1].last);
  } else assert(!ctx.error && phases==36 && ctx.current_frame==36);
 }
 // 标记不可泄漏到多帧、失败后的下次扫描或未标记单帧。
 // The per-draw hint must not leak to multi-frame draws, subsequent recovery or unmarked single frames.
 direct_edges=normal_edges=0;
 RenderContext_t tick={.mode=MODE_DIRECT_MODE_PINS,.cycle_frames=1,.lines_total=688,.frame_done=10,.feed_done_smphr={11,12}};
 for(failure=0;failure<=1;++failure) { tick.error=0; lcd_do_update(&tick); assert(!mode); }
 failure=0; tick.error=0; tick.mode=0; lcd_do_update(&tick);
 tick.mode=MODE_DIRECT_MODE_PINS; tick.cycle_frames=2; lcd_do_update(&tick);
 assert(!mode && direct_edges==4 && normal_edges==4 && warnings==phases);
 puts("LCD lifecycle PASS: incomplete scan, underrun, join-before-reset, normal phases");
}
'''
out = root / 'build/book-tests'
out.mkdir(parents=True, exist_ok=True)
cfile = out / 'lcd_frame_lifecycle.c'
cfile.write_text(harness + production + tests)
binary = out / 'lcd_frame_lifecycle'
subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Wno-unused-function',
                '-fsanitize=address,undefined', '-g', str(cfile), '-o', str(binary)], check=True)
subprocess.run([str(binary)], check=True)
