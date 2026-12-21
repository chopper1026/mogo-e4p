/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：首页 2×4 多尺寸 Bento 网格偏好与旧上下区域兼容层，共用设置恢复事务。
 * English: Home 2x4 multi-size Bento grid preferences with legacy two-region compatibility, sharing settings restore transactions.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    APP_HOME_WIDGET_READING = 0,
    APP_HOME_WIDGET_WEATHER = 1,
    APP_HOME_WIDGET_EMPTY = 2,
    APP_HOME_WIDGET_JOURNAL = 3,
    APP_HOME_WIDGET_MINI_LIBRARY = 4,
    APP_HOME_WIDGET_TYPE_COUNT = 5,
} app_home_widget_t;

enum { APP_HOME_SLOT_TOP, APP_HOME_SLOT_BOTTOM, APP_HOME_SLOT_COUNT };

enum {
    APP_HOME_GRID_COLS = 2,
    APP_HOME_GRID_ROWS = 4,
    APP_HOME_GRID_CELLS = APP_HOME_GRID_COLS * APP_HOME_GRID_ROWS,
    APP_HOME_GRID_MAX_ITEMS = APP_HOME_GRID_CELLS,
    APP_HOME_GRID_STR_CAP = 20, ///< "B1" + 至多 8 项×2 字符 + NUL / "B1" + up to 8 items x 2 chars + NUL
};

typedef enum {
    APP_HOME_PRESET_ALL_IN_ONE = 0, ///< 全能四件套（新机默认） / All-in-one four widgets (default)
    APP_HOME_PRESET_STAGGERED = 1,  ///< 错落四件套 / Staggered Bento four widgets
    APP_HOME_PRESET_DUAL_COL = 2,   ///< 双栏四件套 / Dual-column four widgets
    APP_HOME_PRESET_CLASSIC = 3,    ///< 经典双大卡 / Classic two large cards
    APP_HOME_PRESET_COUNT = 4,
} app_home_preset_t;

typedef struct {
    app_home_widget_t widget; ///< 实际组件（不含 EMPTY） / Real widget (never EMPTY)
    uint8_t col;              ///< 起始列 0..1 / Starting column 0..1
    uint8_t row;              ///< 起始行 0..3 / Starting row 0..3
    uint8_t w;                ///< 跨列 1..2 / Column span 1..2
    uint8_t h;                ///< 跨行 1..2 / Row span 1..2
} app_home_grid_item_t;

typedef struct {
    uint8_t count;
    app_home_grid_item_t items[APP_HOME_GRID_MAX_ITEMS];
} app_home_grid_t;

/// 初始化首页布局：优先读取 home_grid；无新键时无损迁移旧 home_regions；全空新机使用全能四件套。
/// Initialize Home layout: load home_grid first, losslessly migrate legacy home_regions, or default to All-in-One on fresh devices.
void app_home_components_init(bool legacy_weather_enabled);

/// 兼容查询：返回对应上下半区主组件，无则返回留白。/ Legacy query: primary widget in top/bottom half, or Empty.
app_home_widget_t app_home_component_at(unsigned slot);
/// 兼容设置：按经典双 2×2 模式更新并同时提交 home_grid 与 home_regions。/ Legacy two-slot setter syncing both home_grid and home_regions.
bool app_home_component_set(unsigned slot, app_home_widget_t widget);
/// 判断当前首页网格中是否包含该组件（EMPTY 表示是否存在至少一格空位）。/ Check whether the active Home grid contains a widget (EMPTY checks for any free cell).
bool app_home_has_widget(app_home_widget_t widget);

/// 带版本的完整两槽兼容值，用于 v33+ 同事务设置备份恢复（含打卡显隐与迷你书库模式）。
/// Versioned legacy two-slot byte for v33+ settings backup/restore (carries streak visibility and mini-library mode).
uint8_t app_home_components_value(void);
bool app_home_components_value_valid(uint8_t value);
/// 设置恢复提交成功后更新兼容元数据（若无 v71 网格则同时映射为双 2×2 网格），不另写 NVS。
/// Apply legacy byte after restore commits without another NVS write (also projects two 2x2 items when no v71 grid follows).
void app_home_components_apply(uint8_t value);

/// 默认显示题头打卡，不占网格槽位。/ Streak header is visible by default and uses no grid cell.
bool app_home_streak_visible(void);
/// 仅提交成功时改变显隐，不更改手账记录或网格排布。/ Change visibility only after commit without altering journal or grid.
bool app_home_set_streak_visible(bool visible);
/// 迷你书库模式和兼容尾块同事务保存。/ Persist mini-library mode in the shared home_regions byte.
bool app_home_library_recent(void);
bool app_home_library_set_recent(bool recent);

/// 兼容整体提交双 2×2 布局。/ Legacy commit of a two-slot 2x2 pair.
bool app_home_components_save_pair(app_home_widget_t top, app_home_widget_t bottom);

/// 首页阅读统计卡片样式（0热力图/1柱状图/2趋势图），独立存入 NVS read_pico/stats_style。
/// Home reading-stats widget style (0 heatmap / 1 bar / 2 curve), persisted in NVS read_pico/stats_style.
uint8_t app_home_stats_style(void);
bool app_home_set_stats_style(uint8_t style);
void app_home_stats_style_apply(uint8_t style);

/// 首页最近阅读卡片样式（0书刊/1画廊/2叠层），独立存入 NVS read_pico/reading_style。
/// Home recent-reading widget style (0 book spread / 1 gallery / 2 layered), persisted in NVS read_pico/reading_style.
typedef enum {
    APP_HOME_READING_STYLE_EDITORIAL = 0, ///< 书刊样式 / Editorial book spread
    APP_HOME_READING_STYLE_GALLERY = 1,   ///< 画廊样式 / Cover-first gallery
    APP_HOME_READING_STYLE_LAYERED = 2,   ///< 叠层样式 / Overlapping ink band
    APP_HOME_READING_STYLE_COUNT = 3,
} app_home_reading_style_t;

uint8_t app_home_reading_style(void);
bool app_home_set_reading_style(uint8_t style);
void app_home_reading_style_apply(uint8_t style);

/// 首页组件卡片边框样式（0细灰圆角默认/1纸雕浮影/2无边框），独立存入 NVS read_pico/home_card。
/// Home widget card border style (0 soft rounded default / 1 paper lift / 2 borderless), persisted in NVS read_pico/home_card.
typedef enum {
    APP_HOME_CARD_STYLE_SOFT = 0,  ///< 细灰圆角（默认：R=20 + 1px 淡灰细边框）/ Soft rounded border (default)
    APP_HOME_CARD_STYLE_PAPER = 1, ///< 纸雕浮影（R=10 + 2px 实线墨框 + 6px 渐淡纸影）/ Tactile paper lift
    APP_HOME_CARD_STYLE_NONE = 2,  ///< 无边框（纯白圆角卡面，无描边、无阴影）/ Borderless (no stroke, no shadow)
    APP_HOME_CARD_STYLE_COUNT = 3,
} app_home_card_style_t;

uint8_t app_home_card_style(void);
bool app_home_set_card_style(uint8_t style);
void app_home_card_style_apply(uint8_t style);

/* ---- 2×4 Bento 自由网格模型与持久化 / 2x4 Bento Grid Model & Persistence ---- */

/// 校验网格合法性：越界、重叠、非实组件、重复组件均拒绝。/ Validate bounds, overlap, real widget IDs and uniqueness.
bool app_home_grid_valid(const app_home_grid_t *grid);
/// 生成内置 Bento 预设模板。/ Populate a built-in Bento layout preset.
void app_home_grid_preset(app_home_preset_t preset, app_home_grid_t *out);
/// 编码网格为紧凑 ASCII 串（"B1..."），用于 NVS 与 v71 备份。/ Encode grid into compact ASCII ("B1...") for NVS and v71 backups.
bool app_home_grid_encode(const app_home_grid_t *grid, char out[APP_HOME_GRID_STR_CAP]);
/// 解码并校验网格字符串。/ Decode and validate an encoded grid string.
bool app_home_grid_decode(const char *encoded, app_home_grid_t *out);
/// 将合法的旧版 home_regions 字节无损映射为至多两个 2×2 项。/ Losslessly project a valid legacy home_regions byte to up to two 2x2 items.
bool app_home_grid_from_legacy_value(uint8_t legacy_regions, app_home_grid_t *out);

/// 查找指定组件在网格中的索引，不存在返回 -1。/ Return item index for widget, or -1 if absent.
int app_home_grid_find_widget(const app_home_grid_t *grid, app_home_widget_t widget);
/// 查找覆盖 (col, row) 的组件索引，空位返回 -1。/ Return item index covering (col, row), or -1 if empty.
int app_home_grid_item_at_cell(const app_home_grid_t *grid, unsigned col, unsigned row);
/// 计算忽略 ignore_index 项后的 8 位占用掩码（bit = row*2 + col）。/ Return 8-bit occupancy mask excluding ignore_index.
uint8_t app_home_grid_mask_except(const app_home_grid_t *grid, int ignore_index);
/// 检查忽略 ignore_index 项后 (col, row, w, h) 是否完全合法且无重叠。/ Check if (col, row, w, h) fits without overlap.
bool app_home_grid_can_place(const app_home_grid_t *grid, int ignore_index,
                             unsigned col, unsigned row, unsigned w, unsigned h);

/// 纯规划：改变第 index 项尺寸（严格防重叠，越界/轻碰时自动贴边微移）。/ Pure resize planner with edge-nudge and strict anti-overlap.
bool app_home_grid_plan_resize(const app_home_grid_t *grid, unsigned index,
                               unsigned new_w, unsigned new_h, app_home_grid_t *out);
/// 纯规划：将第 index 项移向 (target_col, target_row)；若命中同尺寸项则一键互换。/ Pure move planner with same-size swap.
bool app_home_grid_plan_move(const app_home_grid_t *grid, unsigned index,
                             unsigned target_col, unsigned target_row, app_home_grid_t *out);
/// 纯规划：在 (col, row) 附近添加唯一组件。/ Pure add planner placing a unique widget covering (col, row).
bool app_home_grid_plan_add(const app_home_grid_t *grid, app_home_widget_t widget,
                            unsigned col, unsigned row, unsigned w, unsigned h, app_home_grid_t *out);
/// 纯规划：移除第 index 项。/ Pure remove planner deleting item at index.
bool app_home_grid_plan_remove(const app_home_grid_t *grid, unsigned index, app_home_grid_t *out);

/// 返回当前生效的 2×4 网格（未初始化时自动初始化）。/ Return active 2x4 grid (initializes if needed).
const app_home_grid_t *app_home_grid_get(void);
/// 原子提交新网格至 NVS（同步更新 home_grid 与 home_regions）。/ Atomically persist a new grid to NVS.
bool app_home_grid_save(const app_home_grid_t *grid);
/// 一键套用预设模板并即时保存。/ Apply a built-in preset and persist immediately.
bool app_home_grid_apply_preset(app_home_preset_t preset);
/// 即时保存尺寸变更。/ Resize an item and persist immediately.
bool app_home_grid_resize_item(unsigned index, unsigned new_w, unsigned new_h);
/// 即时保存移动或同尺寸互换。/ Move or same-size swap an item and persist immediately.
bool app_home_grid_move_item(unsigned index, unsigned target_col, unsigned target_row);
/// 即时保存新添加组件。/ Add a unique widget and persist immediately.
bool app_home_grid_add_item(app_home_widget_t widget, unsigned col, unsigned row, unsigned w, unsigned h);
/// 即时保存移除组件。/ Remove an item and persist immediately.
bool app_home_grid_remove_item(unsigned index);

/// 获取当前网格的编码字符串，供 v71 备份导出。/ Encode current grid for v71 settings backup export.
void app_home_grid_encoded_value(char out[APP_HOME_GRID_STR_CAP]);
/// 备份恢复提交成功后应用网格编码，不另写 NVS；非法值忽略。/ Apply restored grid string in memory without another NVS write.
void app_home_grid_apply_encoded(const char *encoded);
