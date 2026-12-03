/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：文件管理与首页请求内容页打开指定文件。
 * English: File manager and home request a specific file in the content pages.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "app.h"
#include "settings.h"

bool app_book_request_open(const char *path);
bool app_book_request_open_from_home(const char *path);
/// 一次性深睡恢复；保持保存的正文位置，显隐沿用当前设置。/ One-shot deep-sleep resume with saved position and current bar settings.
bool app_book_request_resume(const char *path);
/// 从其他页面回到正文：按离开时的书重开，沿用当前显隐设置，返回来源仍是书架。
/// Return to the reading body from another page: reopen the same book with
/// current bar settings, keeping the shelf as the reader's back target.
bool app_book_request_return_to_body(const char *path);
/// 仅导出已打开阅读上下文。/ Export only an already open reader context.
bool app_book_resume_context(char *path, size_t capacity);
bool app_image_request_open(const char *path);
void app_files_request_folder(int folder);
void app_book_request_manage(void);
bool app_book_reader_body_visible(void);
/// 当前电源键短按是否会翻页（无副作用）。/ Whether a short power press currently turns a page (pure query).
bool app_book_power_short_turns_page(void);
/// 阅读态保留按键映射、进度与弹层处理。/ Reading retains its own key mapping, progress and sheets.
bool app_book_reader_keys_active(void);
/// 仅接收主循环已判定的阅读按键手势。/ Handle a reader key gesture already recognized by the loop.
app_redraw_t app_book_key_gesture(app_ctx_t *ctx, unsigned key, app_key_gesture_t gesture);
/// 执行主循环派发的蓝牙翻页器动作（书架/阅读翻页，以及阅读态返回/手动全刷/前光开关）。
/// Handle a Bluetooth remote action dispatched by the loop (shelf/reader page turn, plus reader Back/refresh/frontlight).
app_redraw_t app_book_remote_action(app_ctx_t *ctx, app_reader_key_action_t action);
/// 模式/对比度变化时释放旧格式封面；绘制前由主循环一次调用。/ Drop obsolete cover formats once on mode/contrast changes, before drawing.
void app_book_cover_mode_changed(void);
void app_home_cover_mode_changed(void);

/// 同步前提交仍待保存的阅读位置。/ Flush pending resume points before sync.
bool app_book_flush_for_sync(void);
