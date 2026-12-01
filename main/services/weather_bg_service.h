/*
 * SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
 *
 * 中文：天气组件 9 景云端背景的 TF 卡缓存管理与官方 HTTPS 下载服务；无卡或未下载时由绘制层自动回退内置 1bpp 兜底图。
 * English: TF-card cache management and official HTTPS download service for the 9 weather backgrounds; missing scenes fall back to built-in 1bpp masks.
 */
#pragma once

#include "weather_bg_model.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WEATHER_BG_STATE_IDLE = 0,
    WEATHER_BG_STATE_SYNCING,
    WEATHER_BG_STATE_READY,
    WEATHER_BG_STATE_DISABLED,
    WEATHER_BG_STATE_EMPTY,
    WEATHER_BG_STATE_NO_CARD,
    WEATHER_BG_STATE_NO_SPACE,
    WEATHER_BG_STATE_UNAVAILABLE,
    WEATHER_BG_STATE_CANCELLED,
    WEATHER_BG_STATE_FAILED,
} weather_bg_state_t;

typedef struct {
    weather_bg_state_t state;
    bool busy;
    uint8_t total;
    uint8_t done;
    uint8_t downloaded;
    uint8_t skipped;
    uint8_t failed;
    uint16_t installed_mask;  ///< 9 景本地已装位图（bit 0..8） / Installed bitmask for scenes 0..8
    uint8_t installed_count;  ///< 本地已装张数（0..9） / Local installed count (0..9)
    uint32_t revision;        ///< 状态变更序号，供页面轮询重绘 / Monotonic status revision for UI polling
    char notice[97];          ///< 界面提示文案 / UI status notice
} weather_bg_status_t;

/// 启动时初始化互斥锁与状态（不阻塞访问 TF 卡）。/ Initialize service state at boot without TF I/O.
void weather_bg_service_init(void);

/// 扫描 TF 卡本地已装天气背景并更新位图（非绘制路径调用）。
/// Scan locally cached weather backgrounds on TF card; call outside render().
void weather_bg_refresh_local(void);

/// 失卡/重新挂载通知（失卡绝不访问 TF 卡）。/ Media lost/ready hooks (media-lost never touches TF).
void weather_bg_on_media_lost(void);
void weather_bg_on_media_ready(void);

/// 轻量只读查询。/ Lightweight thread-safe queries.
uint16_t weather_bg_installed_mask(void);
uint8_t weather_bg_installed_count(void);
uint32_t weather_bg_asset_generation(void);
void weather_bg_get_status(weather_bg_status_t *out);
bool weather_bg_busy(void);

/// 解析指定天气场景在 TF 卡上的缓存文件路径（非绘制路径调用）；无可用文件返回 false。
/// Resolve local TF PNG path for a weather scene outside render(); returns false if unavailable.
bool weather_bg_resolve_scene_path(weather_scene_t scene, char *path_out, size_t path_cap);

/// 启动后台任务从官方 HTTPS 源同步全部 9 景天气背景到 TF 卡（跳过 SHA-256 相同的本地文件）。
/// Start background job syncing all 9 weather backgrounds from official HTTPS origin to TF card.
bool weather_bg_start_sync_all(void);

/// 非阻塞取消下载；休眠/离页时调用。/ Non-blocking cancel signal.
void weather_bg_cancel(void);

/// 有界等待下载任务交还 TF 卡与网络租约。/ Boundedly quiesce active download job for storage/sleep handoff.
bool weather_bg_quiesce(unsigned timeout_ms);

/// 清空 TF 卡天气背景缓存（下载中拒绝），使组件回退至内置 1bpp 兜底图。
/// Clear cached weather background PNGs on TF card (rejected while busy).
bool weather_bg_clear_cache(void);

#ifdef __cplusplus
}
#endif
