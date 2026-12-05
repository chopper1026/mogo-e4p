#pragma once
// F4 触摸采样任务：主循环被刷屏等阻塞期间持续采样 CST836U，帧入 SPSC 环形队列；
// 主循环恢复后排空回放，触摸边沿不丢。设计与验证规程见
// docs/local/2026-10-14-f4-touch-sampler-plan.md。
// / F4 touch sampler task: keeps sampling the CST836U while the main loop is
// blocked (refresh etc.), pushing frames into an SPSC ring; the loop drains and
// replays them on wake so press/release edges survive. See the F4 plan doc.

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

// 启动采样任务（core 1 / prio 4 / 默认 5ms 节拍）。false = 创建失败，主循环回退直读。
// / Start the sampler task (core 1, prio 4, 5 ms tick by default). false = creation failed;
// the main loop falls back to direct cst836u_read.
bool touch_sampler_start(cst836u_handle_t tp);

// 采样节拍：页面静止且久无输入时放宽到 20ms，回到输入立刻收紧到默认 5ms。
// 触摸芯片常开扫描与 I2C 事务都按这个节拍发生，静止页面不必每 5ms 醒一次。
// 值域钳制在 [5, 50] ms；窗口内没有新帧就复用最近帧，边沿语义不变。
// / Sampling period: widen to 20 ms while the page is static and quiet, tighten back to the
// default 5 ms on input. The always-on chip scan and its I2C traffic follow this tick, so a
// static page need not wake every 5 ms. Clamped to [5, 50] ms; an empty window reuses the last
// frame, so edge semantics are unchanged.
void touch_sampler_set_period_ms(uint32_t period_ms);

// 任务是否在跑（决定主循环走队列还是直读）。/ Whether the sampler task is live.
bool touch_sampler_active(void);

// 当前积压帧数（读者视角，含覆盖钳制）。/ Frames buffered, reader's view.
unsigned touch_sampler_pending(void);

// 非阻塞弹出一帧；false = 队列空。仅主循环（唯一读者）调用。
// / Non-blocking pop; false when empty. Main loop is the only reader.
bool touch_sampler_pop(touch_frame_t* out);
