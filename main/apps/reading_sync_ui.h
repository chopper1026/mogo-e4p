/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：阅读进度同步子页的生命周期、纯绘制与触控/手势/返回路由接口。
 * English: Lifecycle, paint-only rendering and touch/gesture/back routing for the reading sync subview.
 */
#pragma once
#include "app.h"
#include "ui_gesture.h"
/// 初始化会话选择页。/ Reset the session picker.
void reading_sync_ui_enter(void);
/// 取消工作并收回会话。/ Cancel and join the worker.
void reading_sync_ui_stop(void);
/// 按上次快照纯绘制。/ Draw only the last snapshot.
void reading_sync_ui_draw(uint8_t* fb);
/// 状态变化、延迟热点扫描、握手对端名更新或同步进度达到节流间隔时请求重绘。
/// Redraw on phase changes, deferred hotspot scans, peer names or throttled sync progress updates.
app_redraw_t reading_sync_ui_tick(int64_t now_ms);
/// 同步中先推屏再放行后台交换；同步进度局刷前先暂停工作线程，IP 输入局部更新走快刷。
/// Present the syncing screen before releasing the worker; pause worker for progress partial DU refresh and handle IP partial updates.
bool reading_sync_ui_present(app_ctx_t* ctx, app_redraw_t redraw);
/// 处理触控点击、滑动与输入反馈。/ Handle touch taps, swipes and input feedback.
app_redraw_t reading_sync_ui_tap(app_ctx_t* ctx, const ui_gesture_event_t* ev);
/// 处理实体返回与边缘返回；同步或扫描期间可拦截边缘误触。
/// Handle key and edge Back, guarding accidental edge swipes during active sync or scans.
app_back_result_t reading_sync_ui_back(app_ctx_t* ctx, bool from_edge);
/// 声明当前子页的水平手势归属。/ Report horizontal gesture ownership for the current subview.
app_horizontal_zone_t reading_sync_ui_zone(int x, int y);
/// 在同步首页切换「已有 WiFi / 设备热点」分段标签。/ Step between WiFi and hotspot tabs on the sync menu.
app_redraw_t reading_sync_ui_step_tab(int delta);
