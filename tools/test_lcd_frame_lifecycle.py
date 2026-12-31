#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# 提取真实相位调度函数，模拟 DMA 结束和任务汇合边界。/ Exercise production phase scheduling with mocked DMA and task joins.
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
source_path = Path(sys.argv[1]) if len(sys.argv) > 1 else root / 'components/epdiy/src/output_lcd/render_lcd.c'
source = source_path.read_text()
start = source.index('static void IRAM_ATTR note_feed_fault(')
end = source.index('__attribute__', source.index('static void IRAM_ATTR handle_lcd_frame_done('))
fixed_start = source.index('enum EpdDrawError epd_push_pixels_lcd(')
fixed_end = source.index('#define int_min', fixed_start)
render_api = (root / 'components/epdiy/src/render.c').read_text()
clear_start = render_api.index('static enum EpdDrawError clear_area_cycles(')
clear_end = render_api.index('void epd_renderer_init(', clear_start)
production = source[start:end].replace('__attribute__((optimize("O3")))', '') + source[fixed_start:fixed_end] + render_api[clear_start:clear_end]
harness = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "epd_scan_diag.h"
#include <string.h>
#define IRAM_ATTR
#define NUM_RENDER_THREADS 2
#define EPD_DRAW_EMPTY_LINE_QUEUE 0x400
#define MODE_DIRECT_MODE_PINS 0x1000
#define pdFALSE 0
#define portMAX_DELAY -1
#define portYIELD_FROM_ISR() ((void)0)
typedef int BaseType_t;
typedef void (*frame_done_func_t)(void*,bool);
typedef bool (*line_cb_func_t)(void*,uint8_t*);
typedef struct {int x,y,width,height;} EpdRect;
enum EpdDrawError {EPD_DRAW_SUCCESS, EPD_DRAW_INCOMPLETE_FRAME = 0x1000};
typedef struct { int current, last; } LineQueue_t;
typedef struct {
 epd_feed_fault_t feed_fault;
 int line_threads[2];
 bool frame_ended;
 int display_width,display_height;
 uint8_t *static_line_buffer;
 int mode;
 int lines_consumed, lines_total, error, current_frame, cycle_frames;
 int frame_done, feed_done_smphr[2], feed_tasks[2];
 LineQueue_t line_queues[2];
} RenderContext_t;
static int64_t timer;
static int64_t esp_timer_get_time(void) {return ++timer;}
static int lq_read(LineQueue_t *q, uint8_t *buf) {(void)buf;return q->current==q->last;}
static RenderContext_t *active;
static frame_done_func_t done_cb;
static int notifications, joins, phases, warnings, mode, failure;
static bool fixed_scan, fixed_warning;
static int clear_phases, failed_phase;
static enum EpdDrawError push_pixels_checked(EpdRect area, short time, int color) {
 assert(area.width==1216 && area.height==684 && time==15);
 int phase=clear_phases++%26;
 assert(color==(phase<10 ? 0 : phase<23 ? 1 : 2));
 return clear_phases==failed_phase ? EPD_DRAW_INCOMPLETE_FRAME : EPD_DRAW_SUCCESS;
}
static void push_pixels_populate_line(RenderContext_t *ctx, int color) {(void)ctx;(void)color;}
static bool push_pixels_isr(RenderContext_t *ctx, uint8_t *buf) {(void)ctx;(void)buf;return false;}
static void epd_set_mode(int active) {assert(fixed_scan && mode!=active);mode=active;}
static void epd_lcd_start_frame(void) {assert(fixed_scan && mode && done_cb);}
static void epd_lcd_frame_done_cb(frame_done_func_t cb, void *ctx) {
 done_cb=cb; if (ctx) active=ctx;
}
static void epd_lcd_line_source_cb(line_cb_func_t cb, void *ctx) {(void)cb; (void)ctx;}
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
  active->lines_consumed = failure == 1 ? 680 : 688;
  if (failure == 2) active->error = EPD_DRAW_EMPTY_LINE_QUEUE;
  active->line_queues[0]=(LineQueue_t){11,12};
  active->line_queues[1]=(LineQueue_t){39,40};
  if (!failure) active->line_queues[0]=active->line_queues[1]=(LineQueue_t){5,5};
 assert(done_cb); done_cb(active,fixed_scan ? fixed_warning : failure==3);
 if (!fixed_scan && failure==3) assert(active->feed_fault.cause==EPD_FEED_SHORT);
 } else { joins++; }
}
// 必须在 DMA 完成回调和两个供数任务均退出后报告告警。
// Report warnings only after DMA completion and both feeder tasks have joined.
static bool epd_lcd_report_frame_warning(void) {
 if (fixed_scan) {
  assert(!mode && active->frame_ended && !done_cb);
  return fixed_warning;
 }
 assert(mode && active->frame_ended && !done_cb && joins==NUM_RENDER_THREADS);
 assert(warnings+1==phases);
 warnings++;
 return failure==3;
}
static void lq_reset(LineQueue_t *q) {
 assert(joins==NUM_RENDER_THREADS && warnings==phases); q->current=q->last=0;
}
static void vTaskDelay(int ticks) {(void)ticks;}
'''
tests = r'''
int main(void) {
 uint8_t row[4];
 RenderContext_t feed={.display_width=16,.lines_total=2,.line_threads={2,0}};
 retrieve_line_isr(&feed,row);
 retrieve_line_isr(&feed,row);
 assert(feed.feed_fault.cause==EPD_FEED_UNASSIGNED && feed.feed_fault.line==0 && timer==1);
 feed=(RenderContext_t){.display_width=16,.lines_total=2,.line_threads={0,1}};
 feed.line_queues[0].last=1;
 retrieve_line_isr(&feed,row);
 assert(!feed.error && timer==1);
 retrieve_line_isr(&feed,row);
 assert(feed.feed_fault.cause==EPD_FEED_EMPTY && feed.feed_fault.line==1 && feed.feed_fault.producer==1 && timer==2);
 // 第三种故障已提交所有行，但 DMA 仍报告失步。/ Case 3 loses DMA sync after all rows were fed.
 for (failure=0; failure<4; failure++) {
  RenderContext_t ctx={.lines_total=688,.cycle_frames=36,.frame_done=10,
   .feed_done_smphr={11,12},.feed_tasks={0,1}};
  notifications=joins=phases=warnings=0;
  lcd_do_update(&ctx);
  assert(mode==0 && !done_cb && warnings==phases);
  if (failure) {
   assert(ctx.error & EPD_DRAW_EMPTY_LINE_QUEUE);
   if (failure==1) assert(ctx.feed_fault.cause==EPD_FEED_SHORT && ctx.feed_fault.line==680);
   if (failure==3) assert(ctx.feed_fault.cause==EPD_FEED_SHORT && ctx.feed_fault.line==688);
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
 // 即使所有行已供给，缺 VSYNC 等帧告警也必须拒绝作为白底依据。
 // Even after feeding all lines, reject a frame warning (e.g. missing VSYNC) as a white-baseline reference.
 fixed_scan=true;
 RenderContext_t fixed={.display_width=1216,.display_height=688,.frame_done=10};
 for (int i=0;i<3;++i) {
  failure=(i==1);fixed_warning=(i==2);
  assert(epd_push_pixels_lcd(&fixed,15,1)==(i ? EPD_DRAW_INCOMPLETE_FRAME : EPD_DRAW_SUCCESS));
  assert(!fixed.static_line_buffer && !mode && !done_cb);
 }
 EpdRect screen={0,0,1216,684};
 for (int i=1;i<=26;++i) {
  clear_phases=0;failed_phase=i;
  assert(epd_clear_area_cycles_checked(screen,1,15)==EPD_DRAW_INCOMPLETE_FRAME && clear_phases==i);
  clear_phases=0;
  epd_clear_area_cycles(screen,2,15);
  assert(clear_phases==52);
 }
 clear_phases=failed_phase=0;
 assert(epd_clear_area_cycles_checked(screen,1,15)==EPD_DRAW_SUCCESS && clear_phases==26);
 puts("LCD lifecycle PASS: join-before-reset, normal phases, fixed-scan errors and checked clear abort");
}
'''
# 复用驱动的双缓冲、收尾和时序计算，只替换外设与时钟。
# Exercise the driver's double buffering, completion and timing with mocked peripherals and clock.
driver = (root / 'components/epdiy/src/output_lcd/lcd_driver.c').read_text()
dma = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define CONFIG_IDF_TARGET_ESP32S31 1
#define IRAM_ATTR
#define BOUNCE_BUF_LINES 8
#define LINE_BATCH 1000
#define LCD_LL_EVENT_VSYNC_END 1
#define lcd_ll_get_interrupt_status(...) LCD_LL_EVENT_VSYNC_END
#define lcd_ll_clear_interrupt_status(...) ((void)0)
#define lcd_ll_set_vertical_timing(...) assert(false)
#define lcd_ll_start(...) assert(false)
#define esp_rom_delay_us(...) assert(false)
#define start_ckv_cycles(n) assert((n)==0)
#define DMA_DESCRIPTOR_BUFFER_OWNER_DMA 1
typedef int intr_handle_t, axi_dma_dev_t, gdma_channel_handle_t;
typedef struct {int dev;} lcd_hal_context_t;
typedef struct {uintptr_t tx_eof_desc_addr;} gdma_event_data_t;
typedef struct {struct {int owner;} dw0;} lcd_dma_desc_t;
typedef struct {int le_high_time, line_front_porch, line_end;} LcdLineTiming_t;
typedef struct {int pixel_clock; LcdLineTiming_t line;} LcdEpdConfig_t;
typedef void (*frame_done_func_t)(void*,bool);
typedef bool (*line_cb_func_t)(void*,uint8_t*);
static int64_t now;
static int64_t esp_timer_get_time(void) {return now;}
static bool dma_enabled, panel_enabled, in_isr;
static int stops, completions, work_us, rows;
#define axi_dma_ll_tx_enable_interrupt(dev,ch,mask,en) (dma_enabled=(en))
#define lcd_ll_enable_interrupt(dev,mask,en) (panel_enabled=(en))
#define rmt_ll_tx_stop(...) (++stops)
#define axi_dma_ll_tx_clear_interrupt_status(...) assert(!dma_enabled)
#define lcd_ll_enable_auto_next_frame(...) ((void)0)
#define lcd_ll_fifo_reset(...) ((void)0)
#define gdma_reset(...) ((void)0)
#define lcd_ll_stop(...) ((void)0)
#define gdma_stop(...) ((void)0)
#define esp_cache_msync(...) ((void)0)
#define ESP_LOGW(...) assert(!in_isr)
'''
dma += driver[driver.index('typedef enum {\n    LCD_FINISH_NONE'):driver.index('static void start_ckv_cycles(')]
dma += driver[driver.index('static void lcd_isr_vsync('):driver.index('static void register_scan_interrupts(')]
dma += driver[driver.index('static void rebuild_line_geometry('):driver.index('void epd_lcd_set_line_timing(')]
dma += r'''
static uint8_t buffers[2][BOUNCE_BUF_LINES];
static lcd_dma_desc_t nodes[2];
static bool row(void *payload, uint8_t *dst) {
 (void)payload;
 assert(dst == &buffers[(rows/8)%2][rows%8]);
 if (++rows%8==0) now+=work_us;
 return false;
}
static void done(void *payload, bool incomplete) {
 (void)payload;
 assert(incomplete==(lcd.frame_warning.reason!=LCD_FINISH_NONE));
 assert(!dma_enabled && !panel_enabled && !lcd.line_source_cb);
 assert(++completions==1);
}
static void begin(int mhz) {
 completions=stops=rows=work_us=0;
 lcd.dma_nodes=nodes;
 lcd.bounce_buffer[0]=buffers[0]; lcd.bounce_buffer[1]=buffers[1];
 lcd.display_lines=688; lcd.line_bytes=1; lcd.lcd_res_h=304;
 lcd.config.line=(LcdLineTiming_t){4,8,mhz==20?4:8};
 lcd.config.pixel_clock=mhz*1000000;
 rebuild_line_geometry(mhz);
 assert(lcd.bounce_us==(mhz==20?128:216));
 epd_lcd_frame_done_cb(done,NULL);
 epd_lcd_line_source_cb(row,NULL);
'''
frame_start = driver[driver.index('void IRAM_ATTR epd_lcd_start_frame()'):]
dma += frame_start[frame_start.index('    gdma_reset('):frame_start.index('    // the start of DMA')]
dma += r'''
 assert(rows==16 && !lcd.frame_finishing && !lcd.previous_eof);
 scan_interrupts(true);
 lcd.frame_t0_us=++now;
}
static void eof(uintptr_t desc, int dt) {
 gdma_event_data_t data={.tx_eof_desc_addr=desc};
 now=(lcd.eof_last_us ? lcd.eof_last_us : now)+dt;
 in_isr=true;
 lcd_rgb_panel_eof_handler(0,&data,NULL);
 in_isr=false;
}
static void run_blocks(int n) {
 for (int i=0;i<n;++i) eof(1+i%2,lcd.bounce_us);
}
static void finish(lcd_finish_reason_t expected) {
 int before=rows;
 in_isr=true;
 lcd_isr_vsync(NULL);
 in_isr=false;
 eof(1,128);
 assert(rows==before && !lcd.batches && completions==1 && lcd.frame_warning.reason==expected);
 assert(epd_lcd_report_frame_warning()==(expected!=LCD_FINISH_NONE));
 assert(!epd_lcd_report_frame_warning());
}
int main(void) {
 begin(20); run_blocks(86); assert(!completions && !stops); finish(LCD_FINISH_NONE);
 begin(20); run_blocks(83); assert(rows==680); finish(LCD_FINISH_VSYNC);
 begin(20); run_blocks(84); eof(2,128);
 assert(rows==688 && stops==1); finish(LCD_FINISH_REPEAT);
 // 首次中断也可能已错过整块。/ The first serviced interrupt can already be a block late.
 begin(20); eof(2,256); assert(rows==16 && stops==1 && lcd.eof_dt_max_us==256); finish(LCD_FINISH_GAP);
 begin(20); eof(1,128); eof(2,255); assert(!completions);
 eof(1,256); assert(rows==32 && stops==1); finish(LCD_FINISH_GAP);
 begin(12); eof(1,216); eof(2,431); assert(!completions);
 eof(1,432); assert(rows==32 && stops==1); finish(LCD_FINISH_GAP);
 begin(20); work_us=127; eof(0,128); assert(!completions);
 work_us=128; eof(0,128); assert(rows==32 && stops==1); finish(LCD_FINISH_REFILL);
 begin(20); run_blocks(129); assert(completions==1); finish(LCD_FINISH_NO_VSYNC);
 begin(20); run_blocks(86); finish(LCD_FINISH_NONE);
 puts("LCD DMA PASS: alternating buffers, short frame, repeated descriptor, gap, refill, VSYNC and restart");
}
'''
out = root / 'build/book-tests'
out.mkdir(parents=True, exist_ok=True)
for name, code in [('lcd_frame_lifecycle', harness + production + tests), ('lcd_dma', dma)]:
    cfile = out / (name + '.c')
    cfile.write_text(code)
    binary = out / name
    subprocess.run(['cc', '-I', str(root/'components/epdiy/src'), '-std=c11', '-Wall', '-Wextra', '-Wno-unused-function',
                    '-fsanitize=address,undefined', '-g', str(cfile), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
