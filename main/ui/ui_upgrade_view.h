/*
 * SPDX-FileCopyrightText: 2026 mogo
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * 中文：系统升级页纯绘制与命中测试视图（留白画报风：主态、确认态、更新日志态）。
 * English: Paint-only and hit-test view for System Upgrade (main, confirm and changelog views).
 *
 * 冻结：仅做纯绘制与几何命中，不触发网络、闪存写、TF 读写或修改设置。
 * Frozen: Pure painting and geometry hit-testing only; never touch network, flash writes, TF I/O or settings.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "epdiy.h"
#include "ota_history.h"
#include "ota_online.h"

#ifdef __cplusplus
extern "C" {
#endif

/// 系统升级页面子视图模式。/ Sub-view modes of the System Upgrade page.
typedef enum {
    UI_UPGRADE_VIEW_MAIN = 0,     ///< 主界面（状态徽章、操作/进度、历史预览、自动检查）/ Main screen
    UI_UPGRADE_VIEW_CONFIRM,      ///< 发现新版本 / 本地确认页 / Update confirmation screen
    UI_UPGRADE_VIEW_HISTORY,      ///< 最近一次 OTA 完整更新日志页 / Full changelog screen
} ui_upgrade_mode_t;

/// 系统升级页面交互动作。/ Interactive actions returned by hit-testing.
typedef enum {
    UI_UPGRADE_ACT_NONE = 0,
    UI_UPGRADE_ACT_CHECK,          ///< 检查系统更新 / Check for updates
    UI_UPGRADE_ACT_CANCEL,         ///< 取消检查或下载 / Cancel check or download
    UI_UPGRADE_ACT_OPEN_CONFIRM,   ///< 打开新版本确认页 / Open confirmation view
    UI_UPGRADE_ACT_CONFIRM_START,  ///< 立即更新 / Confirm and start update
    UI_UPGRADE_ACT_CONFIRM_LATER,  ///< 稍后提醒 / Dismiss confirmation
    UI_UPGRADE_ACT_TOGGLE_AUTO,    ///< 切换自动检查 OTA / Toggle automatic OTA checks
    UI_UPGRADE_ACT_OPEN_HISTORY,   ///< 打开完整更新日志 / Open full changelog view
    UI_UPGRADE_ACT_CLOSE_HISTORY,  ///< 返回系统升级主态 / Return from changelog view
} ui_upgrade_action_t;

/// 纯只读渲染快照，由控制器装配。/ Paint-only render snapshot assembled by the settings controller.
typedef struct {
    const pico_update_status_t *status;  ///< 当前联网更新状态 / Current online OTA status
    const ota_history_t *history;        ///< TF 卡中加载的最近一次升级记录 / Latest TF-backed OTA history
    const char *running_version;         ///< 当前运行固件版本 / Running firmware version
    const char *build_date;              ///< 固件构建日期 YYYY-MM-DD（可为空）/ Firmware build date YYYY-MM-DD
    const char *local_candidate;         ///< 本地 TF 升级候选版本（隐藏兼容态）/ Local TF candidate version
    ui_upgrade_mode_t mode;              ///< 当前子视图 / Active sub-view
    bool confirm_online;                 ///< 确认页是否为联网更新 / Whether confirm view is online OTA
    bool auto_ota;                       ///< 自动检查 OTA 开关状态 / Auto-check OTA toggle state
    bool signed_build;                   ///< 是否启用官方签名模式 / Whether official signed OTA is enabled
} ui_upgrade_view_t;

/// 增量进度局刷追踪状态（保证不擦除已完成的黑色进度段）。
/// Incremental progress-delta state ensuring completed black segments are never erased.
typedef struct {
    int bar_width;                       ///< 已绘制的黑色进度条像素宽 / Painted black bar width in pixels
    uint32_t percent;                    ///< 已绘制百分比 / Last painted percentage
} ui_upgrade_progress_state_t;

/// 计算下载百分比（0..100）。/ Compute download percentage (0..100).
uint32_t ui_upgrade_percent(const pico_update_status_t *status);

/// 进度局刷区域（严格收敛在下载进度卡内部）。/ Partial refresh bounds strictly inside the progress card.
EpdRect ui_upgrade_progress_area(void);

/// 确认页底部左右按钮矩形（供绘制与测试共用）。/ Confirm-view action button rectangles.
EpdRect ui_upgrade_confirm_button_rect(bool online, bool accept);

/// 按 UTF-8 与实测字宽切分一行更新日志。/ Extract one wrapped release-note line on UTF-8 boundaries.
bool ui_upgrade_next_note_line(const char **cursor, char *line, size_t cap, int px, int max_width);

/// 完整绘制系统升级页内容区（不含顶部状态栏、返回题头与底栏）。
/// Paint the full System Upgrade content area (excluding status bar, back header and bottom nav).
void ui_upgrade_view_draw(uint8_t *fb, const ui_upgrade_view_t *view,
                          ui_upgrade_progress_state_t *progress);

/// 下载期间仅更新百分比、增量进度条与已下载字节数，不擦除已完成黑色段。
/// Update only percent, additive bar fill and byte counts during download without erasing completed ink.
void ui_upgrade_view_draw_progress_delta(uint8_t *fb, const pico_update_status_t *status,
                                         ui_upgrade_progress_state_t *progress);

/// 内容区点击命中测试（不含顶部返回键与底栏）。/ Hit-test the content area (excluding header back & nav bar).
ui_upgrade_action_t ui_upgrade_view_hit(const ui_upgrade_view_t *view, int x, int y);

#ifdef __cplusplus
}
#endif
