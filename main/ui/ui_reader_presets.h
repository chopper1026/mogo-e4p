/*
 * SPDX-FileCopyrightText: 2026 mogo
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * 中文：阅读排版样式（5 槽位预设）纯绘制界面与共用命中几何：入口胶囊、半屏 5 卡片抽屉、
 *       矢量迷你书页微缩图、操作菜单、替换/删除确认弹层与重命名页面。
 * English: Pure-paint UI and shared hit geometry for 5 reader typography presets: typography-sheet
 *          entry pill, half-screen 5-card drawer, vector miniature page thumbnails, action/confirm
 *          modals and rename screen.
 *
 * 冻结：本模块所有绘制接口必须纯绘制，严禁磁盘 I/O、修改设置或动态分配内存。
 * Frozen: every draw entry point in this module must stay paint-only with zero disk I/O,
 *         settings mutation or heap allocation.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "epdiy.h"
#include "../settings/reader_presets.h"
#include "ui_text_edit.h"

#ifdef __cplusplus
extern "C" {
#endif

/// 半屏「排版样式」抽屉顶边 Y 坐标（上方 0..380 保留真实书页正文实时预览）。
/// Top Y of the in-reader typography presets sheet (0..380 previews live book body).
#define UI_READER_PRESETS_SHEET_TOP 380

/// 重命名编辑页键盘顶边 Y 坐标。/ Keyboard top Y on the preset rename screen.
#define UI_READER_PRESETS_RENAME_KB_TOP 560

typedef enum {
    UI_PRESET_MODAL_NONE = 0,
    UI_PRESET_MODAL_ACTIONS,         ///< 操作菜单：替换 / 重命名 / 删除 / Action menu: replace / rename / delete
    UI_PRESET_MODAL_CONFIRM_REPLACE, ///< 二次确认：用当前配置替换 / Confirm overwrite with current settings
    UI_PRESET_MODAL_CONFIRM_DELETE,  ///< 二次确认：删除此样式 / Confirm delete slot
} ui_preset_modal_t;

typedef struct {
    const reader_preset_store_t *store; ///< 已加载的 5 槽位快照；无卡或读取失败时为空 / Loaded 5-slot snapshot, NULL on missing card or read error
    bool card_mounted;                  ///< TF 卡是否已挂载 / Whether TF card is mounted
    int active_slot;                    ///< 与当前配置匹配的槽位索引（0..4），无匹配为 -1 / Matching slot index or -1
    int pressed_more_slot;              ///< 当前按住「···」按钮的槽位（0..4），无按压为 -1 / Currently pressed more-button slot or -1
    ui_preset_modal_t modal;            ///< 当前二级弹层 / Active modal overlay
    int modal_slot;                     ///< 弹层目标槽位（0..4） / Target slot for active modal
    const char *notice;                 ///< 底部状态提示（可为空或 NULL） / Optional footer notice
} ui_reader_presets_view_t;

typedef enum {
    UI_PRESET_HIT_NONE = 0,
    UI_PRESET_HIT_OUTSIDE,         ///< 点击抽屉上方正文区 / Tap above sheet to dismiss
    UI_PRESET_HIT_BACK,            ///< 左上返回按钮 / Top-left Back button
    UI_PRESET_HIT_RETRY,           ///< 重新读取已挂载的卡 / Retry reading the mounted card
    UI_PRESET_HIT_CARD,            ///< 点击卡片主体（空槽保存，已存切换） / Card body tap (save empty or apply saved)
    UI_PRESET_HIT_CARD_MORE,       ///< 点击已保存卡片右侧「···」按钮 / Right-side more button on a saved card
    UI_PRESET_HIT_MODAL_REPLACE,   ///< 操作菜单：用当前配置替换 / Action: overwrite with current
    UI_PRESET_HIT_MODAL_RENAME,    ///< 操作菜单：重命名 / Action: rename
    UI_PRESET_HIT_MODAL_DELETE,    ///< 操作菜单：删除 / Action: delete
    UI_PRESET_HIT_MODAL_CANCEL,    ///< 弹层取消或点击遮罩 / Modal cancel or backdrop
    UI_PRESET_HIT_MODAL_CONFIRM,   ///< 二次确认按钮 / Confirm button on replace/delete dialog
} ui_preset_hit_kind_t;

typedef struct {
    ui_preset_hit_kind_t kind;
    int slot; ///< 命中的槽位索引（0..4），非槽位事件为 -1 / Hit slot index (0..4) or -1
} ui_preset_hit_t;

/// 「字体与排版」标题栏右上角的「预设」入口胶囊矩形与纯绘制，数量仅在列表显示。
/// Shared rect and paint helper for the Typography header's Presets pill; counts appear only in the list.
EpdRect ui_reader_presets_entry_rect(int font_sheet_top);
void ui_reader_presets_draw_entry(uint8_t *fb, int font_sheet_top, bool has_saved_presets);

/// 槽位卡片矩形与右侧「···」按钮矩形（供绘制、点击与长按命中共享）。
/// Card bounds and right-side more-button bounds shared across paint, tap and long-press hits.
EpdRect ui_reader_presets_card_rect(int slot);
EpdRect ui_reader_presets_more_rect(int slot);

/// 单独重绘指定槽位右侧「···」按钮的按压/常态外观，供极速局刷点击反馈复用。
/// Paint only one slot's right-side more button in pressed or idle state for instant local feedback.
void ui_reader_presets_draw_more_button(uint8_t *fb, int slot, bool active, bool pressed);

/// 格式化预设显示名称（自定义名原样输出，空名按当前语言格式化「预设 N」）。
/// Format display name (custom name verbatim, empty formatted as localized "预设 N").
void ui_reader_presets_display_name(const reader_preset_t *preset, int slot, char *out, size_t cap);

/// 纯绘制「排版样式」抽屉内容与弹层（调用方先绘制抽屉外壳与返回图标，或由本接口负责内容层）。
/// Paint drawer contents and modals after caller paints draw_sheet() and draw_sheet_back().
void ui_reader_presets_draw(uint8_t *fb, const ui_reader_presets_view_t *view);

/// 命中测试「排版样式」抽屉与当前弹层。/ Hit-test the presets drawer and any active modal.
ui_preset_hit_t ui_reader_presets_hit_test(const ui_reader_presets_view_t *view, uint16_t x, uint16_t y);

/// 长按卡片命中测试（仅在无弹层且命中已保存卡片时返回槽位 0..4，否则 -1）。
/// Long-press hit-test: returns occupied slot 0..4 when no modal is open, else -1.
int ui_reader_presets_long_press_slot(const ui_reader_presets_view_t *view, uint16_t x, uint16_t y);

/// 重命名编辑页共用几何与纯绘制（复用意图与 app_book 书名编辑页一致）。
/// Shared geometry and pure painting for the preset rename screen.
EpdRect ui_reader_presets_rename_back_rect(void);
EpdRect ui_reader_presets_rename_save_rect(void);
EpdRect ui_reader_presets_rename_clear_rect(void);
EpdRect ui_reader_presets_rename_field_rect(void);
void ui_reader_presets_rename_draw(uint8_t *fb, const reader_preset_t *preset, int slot,
                                   const ui_text_edit_t *edit, const char *notice);

#ifdef __cplusplus
}
#endif
