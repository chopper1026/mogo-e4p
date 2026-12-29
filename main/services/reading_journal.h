/*
 * SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * 中文：UI 任务持有阅读统计模型，后台快照写入 TF 卡 .readpico/reading-stats/ 的总索引与按月分片。
 * English: UI-owned reading statistics with background snapshots of the TF-card .readpico/reading-stats/ index and monthly shards.
 */
#pragma once
#include "reading_journal_model.h"
#include "esp_err.h"
#include <stdio.h>

/// 事件或轮询调用；日期、介质或状态变化返回true，禁止从render调用。
/// Events/polls only; returns true on date, media or state changes; never call from render.
bool app_reading_journal_poll(void);
/// 阅读空闲时投递到期快照，忙时保留脏数据。/ Submit a due snapshot while reading is quiet, retaining edits when busy.
void app_reading_journal_idle(void);
/// 阅读暂停时更新日期与介质状态，不触发周期保存。/ Refresh date and media while reading is paused, without a periodic flush.
void app_reading_journal_reader_poll(void);
/// 成功开书/翻页及有效正文计时入口，pct为0..100整数进度或-1表示未知。
/// Successful open/turn and active-body time; pct is 0..100 integer progress or -1 if unknown.
void app_reading_journal_record(const char *path, const char *title, uint32_t file_size,
                                unsigned chapter, uint32_t milliseconds, uint32_t turns, int pct);
/// 锁屏/离页/卸载前立即尝试保存；失败保留内存，下次重试。
/// Flush on lock/exit/handoff; retain memory on failure for retry.
bool app_reading_journal_flush(void);

/// TF卡介质事件回调，由 app_media 在拔卡/插卡时调用。
/// TF-card lifecycle callbacks invoked by app_media on card removal or mount.
void app_reading_journal_on_media_lost(void);
void app_reading_journal_on_media_ready(void);

/// 备份兼容入口：新备份写入空标记(0)，读取兼容旧版v48..v59内嵌KJR2手账段。
/// Backup compatibility hooks: new backups write 0 (stats live on TF), while reads validate legacy KJR2 payloads.
esp_err_t app_reading_journal_backup_write(FILE *file);
esp_err_t app_reading_journal_backup_read(FILE *file, bool apply, bool *needs_volume);

/// 分类改名/移书时跨所有月份保持书籍身份与路径。
/// Retain book identity and path across all stored months during category moves or renames.
bool app_reading_journal_relocate(const char *old_path, const char *new_path, uint32_t file_size);
/// 查询统计记录中是否已存在指定书籍身份。/ Check whether a book identity exists in the loaded catalog or active month.
bool app_reading_journal_has_book(uint64_t book_id);

/// 事件线程预加载指定历史月份或单书统计详情到PSRAM缓存，供纯绘制render()读取。
/// Event-thread loaders populating PSRAM caches for pure paint-only render().
void app_reading_journal_select_month(uint32_t ym);
bool app_reading_journal_load_book_detail(uint64_t book_id);
/// 开书前重新核对缓存路径的身份；失败返回 NULL 并更新详情按钮状态。/ Recheck the cached path before opening; return NULL and update button state on mismatch.
const char *app_reading_journal_open_book_path(void);

/// 只读快照查询（纯内存，安全用于render）。/ Read-only snapshot getters safe for render().
const reading_journal_model_t *app_reading_journal_model(void);
const reading_stats_month_t *app_reading_journal_month(uint32_t ym);
const reading_stats_book_detail_t *app_reading_journal_book_detail(void);
const reading_journal_date_t *app_reading_journal_today(void);
bool app_reading_journal_card_ready(void);
const char *app_reading_journal_notice(void);
