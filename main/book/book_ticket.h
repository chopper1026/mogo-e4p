/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：记录实际阅读时长和翻页，并绘制票根锁屏。
 * English: Record actual reading time and turns, and paint the ticket lock face.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/// 锁屏延迟落盘期间的当前阅读内存快照；仅供票根与书籍封面壁纸只读合并未落盘增量。
/// Read-only in-memory reader snapshot for deferred lock persistence; tickets and cover locks merge unsaved deltas without pre-present flash writes.
typedef struct {
    bool active;              ///< 是否存在有效内存快照 / Whether an active live snapshot is present
    char path[288];           ///< 当前在读书籍路径 / Active book path
    uint32_t file_size;       ///< 文件字节数，用于校验快照匹配 / File size in bytes for snapshot validation
    uint16_t chapter;         ///< 当前章节索引 / Active chapter index
    uint8_t pct;              ///< 当前阅读百分比 / Active progress percentage
    uint32_t pending_seconds; ///< 尚未写入 NVS 的累计秒数 / Unflushed reading seconds
    uint32_t pending_turns;   ///< 尚未写入 NVS 的翻页数 / Unflushed page turns
} book_ticket_live_t;

/// 设置或清空锁屏前内存阅读快照（传 NULL 或非活跃时清空）。
/// Publish or clear the pre-lock in-memory reader snapshot (clears on NULL or inactive).
void book_ticket_set_live(const book_ticket_live_t *live);
/// 读取当前活跃快照中的书籍路径；无活跃快照时清空 out 并返回 false。
/// Copy the active live snapshot book path; clears out and returns false when inactive.
bool book_ticket_live_path(char *out, size_t cap);

/// 由主任务捕获日期，后台写入不读取电源或时区状态。/ Capture the day on the UI, keeping power and timezone state off the writer.
uint32_t book_ticket_day(void);
/// 写入指定本地日期的增量。/ Record a delta for the captured local day.
esp_err_t book_ticket_record_day(uint32_t seconds, uint32_t turns, uint32_t day);
esp_err_t book_ticket_record(uint32_t seconds, uint32_t turns);
/// 近 30 天（最早到今天）的实测阅读秒数；时钟无效时返回 false 且清零。
/// Measured seconds for the last 30 days, oldest to today; false and zeroed without a valid clock.
bool book_ticket_recent_days(uint32_t seconds[30]);
/// 当前月每日真实阅读秒数，兼容旧30日记录；无有效日期返回 false。/ Current-month measured seconds with legacy 30-day migration; false without a valid date.
bool book_ticket_month_days(int year, int month, uint32_t seconds[31]);
/// 按背景与样式偏好叠加票根或先铺书籍封面；无最近阅读记录时返回 false。/ Paint a ticket over the current frame or a full-screen book cover using saved style/background; false without reading history.
bool book_ticket_draw(uint8_t *fb, bool reader_background);

/// 预览指定票根样式与背景，不修改持久偏好。/ Preview a specific ticket style and background without changing preferences.
bool book_ticket_preview_style(uint8_t *fb, bool cover_background, uint8_t style);

/// 按当前待机票根样式预览独立背景选项，不修改持久偏好。/ Preview a background using the active standby ticket style without changing preferences.
bool book_ticket_preview(uint8_t *fb, bool cover_background);
/// 开始批量预览，共用最近一本书的高清灰度图。/ Share the last book's gray planes across batch previews.
void book_ticket_cache_begin(void);
/// 正常离页时可为待机封面票根保留所需灰度图。/ On normal close, optionally keep the planes needed for standby.
void book_ticket_cache_end(bool keep_for_lock);
/// 在 UI 安全边界释放全部票根封面，不改变选图器状态。/ Release all ticket covers at a UI safe point without closing the picker.
void book_ticket_cache_clear(void);
