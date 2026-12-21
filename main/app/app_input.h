/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：主循环的同步触摸摄取与手势分发；不读取硬件、不持有采样队列或决定页面切换。
 * English: Synchronous loop touch ingestion and gesture dispatch; no hardware reads, sampler-queue ownership or navigation decisions.
 */
#pragma once
#include "app.h"
#include "touch_sampler.h"
#include "ui_gesture.h"
#include "sdkconfig.h"

enum { APP_INPUT_BACKLOG_MS = 100, APP_INPUT_MAX_AGE_MS = 300 };

typedef struct {
    int64_t cutoff_ms; ///< 最近一次更换目标的时刻 / Last target change
    bool cutoff_set; ///< 尚未切换时允许时间戳零 / Admit time zero before the first transition
    bool down; ///< 原始触点仍在 / Physical contact in progress
    bool discard; ///< 等待真实抬手 / Wait for physical lift
    bool limited; ///< 当前批积压 / Delayed batch
    bool used; ///< 本批已接纳普通操作 / Ordinary contact already admitted
} app_input_gate_t;

typedef enum {
    APP_INPUT_NORMAL,       ///< 普通起手 / Ordinary down
    APP_INPUT_ORDERED,      ///< 同键双击或键盘 / Same-key double press or keyboard
    APP_INPUT_LATEST_TAB,   ///< 连续可见底栏的末次选择 / Latest choice on a continuously visible bar
    APP_INPUT_SUPERSEDED,   ///< 已有更新触点或轨迹无效 / Superseded or invalid contact
} app_input_order_t;

/// 切换目标后隔离旧接触，快捷层可继续持有开层下拉。/ Fence old contacts, optionally preserving a quick-layer pull.
void app_input_boundary(app_input_gate_t *gate, int64_t now_ms, bool retain_pull);
/// 返回 true 时取消跟踪。仅在已验证可见性、时效和队尾归属后传入 APP_INPUT_LATEST_TAB。
/// True cancels tracking. Use APP_INPUT_LATEST_TAB only after checking visibility, age and queue ownership.
bool app_input_reject(app_input_gate_t *gate, bool first, bool touched, bool interrupted,
                      int64_t sample_ms, int64_t now_ms, app_input_order_t order);

/// 主循环提供原有呈现入口，仍在手势回调之后同步执行。
/// The loop provides its existing presenter, called synchronously after the gesture callback.
typedef void (*app_input_present_t)(app_ctx_t *ctx, const app_desc_t *app,
                                    ui_gesture_t *gesture, app_redraw_t redraw);

typedef struct {
    bool contact; ///< 原始接触尚未抬起 / Raw contact has not lifted
    bool blocked; ///< 本次接触隔离至抬起 / Quarantine this contact until lift
    bool disabled; ///< 上帧屏幕禁触状态 / Previous screen-touch policy
} app_input_touch_filter_t;
/// 先按物理三键筛选，再变换屏内坐标；策略禁触时隔离至物理抬起。
/// Check raw cover keys before mapping screen coordinates; quarantine disabled contacts until physical lift.
/// 返回 true 时取消所有输入跟踪，不合成释放事件。/ On true, cancel input tracking without synthesizing a release.
bool app_input_filter_screen_touch(app_input_touch_filter_t *filter, app_touch_t *touch,
                                    esp_err_t err, bool disabled);
/// 丢弃已摄取接触，不向控件发送释放沿。/ Drop an ingested contact without delivering a release edge.
void app_input_drop_contact(app_touch_t *latest, bool *was_touched);
/// 重建采样帧的坐标、触点数和按下状态；不回放多点载荷或原始寄存器。
/// Rebuild frame coordinates, contact count and contact state without replaying multipoint payloads or raw registers.
void app_input_frame_to_touch(const touch_frame_t *frame, app_touch_t *touch);
/// 先判边沿、记诊断，再去抖并更新 ctx；was_touched 仍由调用方在原分发位置提交。
/// Detect edges and record diagnostics before debounce/context updates; caller still commits was_touched at its existing dispatch point.
/// frame_ms 使用原采样或直读时间，last_input_ms 只在成功读取的接触或释放帧更新。
/// frame_ms retains sampler/direct-read time; only successfully read contact/release frames update last_input_ms.
void app_input_ingest_touch_frame(app_ctx_t *ctx, app_touch_t *latest,
                                  const app_touch_t *touch, esp_err_t err,
                                  bool *was_touched, int64_t frame_ms,
                                  int64_t *last_input_ms, bool *pressed, bool *released);
/// 浮层、菜单或读错时不分发；回调、呈现、consumed 的先后顺序保持不变。
/// Do not dispatch while an overlay/menu owns input or reads fail; retain callback, presentation and consumed ordering.
void app_input_dispatch_gesture_frame(app_ctx_t *ctx, const app_desc_t *app,
                                      ui_gesture_t *gesture, esp_err_t err,
                                      bool owned_by_other, app_input_present_t present);
/// 取消页内装饰时保护已有导航请求；先重置识别器再用公共呈现入口刷新。
/// Protect pending navigation during decoration cancellation; reset recognition before using the public presenter.
void app_input_cancel_gesture(app_ctx_t *ctx, const app_desc_t *app, ui_gesture_t *gesture);

#if CONFIG_TOUCH_DIAG
typedef struct {
    unsigned press; ///< 按下边沿 / Press edges
    unsigned tap; ///< 点击 / Taps
    unsigned swipe; ///< 滑动 / Swipes
    unsigned longp; ///< 长按 / Long presses
    unsigned cancel; ///< 识别取消 / Recognition cancels
    unsigned multi; ///< 多点序列 / Multipoint sequences
} app_input_diag_counts_t;
/// 原统计日志按原时机读取，不清零累计计数。
/// Read cumulative counters at the existing statistics-log point without resetting them.
app_input_diag_counts_t app_input_diag_counts(void);
#endif
