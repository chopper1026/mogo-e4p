#pragma once
// F4 触摸采样任务：主循环被刷屏等阻塞期间持续采样 CST836U，帧入 SPSC 环形队列；
// 主循环按起手时效和落屏边界筛选后，逐帧回放有效接触。
// F4 samples the CST836U into an SPSC ring during stalls. The loop replays
// admitted contacts after checking age and presentation boundaries.

#include <stdbool.h>
#include <stdint.h>

#include "cst836u.h"

// 单帧 16 字节：手势机与去抖全部以 ms 粒度工作（长按 500ms 等窗口均用
// ctx.now_ms），µs 精度无消费者。t_ms 保留 esp_timer 毫秒全宽：回放会把帧时间戳
// 写回 last_input_ms，32 位回绕会让连续开机 49.7 天后的自动休眠计时直接判成超时。
// / 16-byte frame: every consumer works at ms granularity. t_ms keeps the full-width
// esp_timer ms value: replay feeds frame timestamps back into last_input_ms, where a
// 32-bit wrap would read as an expired idle timeout after 49.7 days of uptime.
typedef struct {
    int64_t t_ms;
    uint16_t x;
    uint16_t y;
    uint8_t count;
    uint8_t touched;
    bool interrupted; ///< 上一帧后读失败或丢帧。/ Read error or dropped frames since the previous sample.
} touch_frame_t;

// 启动采样任务（core 1 / prio 4 / 5ms 节拍）。false = 创建失败，主循环回退直读。
// / Start the sampler task (core 1, prio 4, 5ms tick). false = creation failed;
// the main loop falls back to direct cst836u_read.
bool touch_sampler_start(cst836u_handle_t tp);

// 任务是否在跑（决定主循环走队列还是直读）。/ Whether the sampler task is live.
bool touch_sampler_active(void);

// 当前积压帧数（读者视角，含覆盖钳制）。/ Frames buffered, reader's view.
unsigned touch_sampler_pending(void);

// 积压帧中是否存在实际触碰（忽略未接触的周期空帧）。/ True if any buffered frame has active touch contact (ignores untouched periodic frames).
bool touch_sampler_has_touch(void);

/// 单读者预览未消费帧，越界或溢出时失败。/ Single-reader lookahead fails on overrun or out-of-range offset.
bool touch_sampler_peek(unsigned offset, touch_frame_t *out);

// 非阻塞弹出一帧；false = 队列空。仅主循环（唯一读者）调用。
// / Non-blocking pop; false when empty. Main loop is the only reader.
bool touch_sampler_pop(touch_frame_t* out);

/// 只取截止时刻内的下一帧，之后的新接触留给正常路由。/ Leave samples newer than the cutoff to normal routing.
bool touch_sampler_pop_through(touch_frame_t *out, int64_t cutoff_ms);
