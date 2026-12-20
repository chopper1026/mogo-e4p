/*
 * 中文：全宽天气组件绘制、云端 4bpp 背景同步与命中区域，绘制路径不启动网络或访问 TF 卡。
 * English: Full-width weather rendering, TF-cached 4bpp background sync and hit regions; drawing never touches network or TF.
 */
#pragma once
#include "epdiy.h"
#include "ui_home_grid.h"
#include "weather_service.h"
typedef enum { UI_WEATHER_NONE, UI_WEATHER_CITY, UI_WEATHER_TODAY, UI_WEATHER_TOMORROW, UI_WEATHER_REFRESH, UI_WEATHER_SETTINGS } ui_weather_action_t;
bool ui_weather_prepare(void);
void ui_weather_release(void);
/// 释放已缓存的 TF 卡 4bpp 天气背景（失卡或低内存清理时调用，不触碰 TF 卡）。
/// Release cached 4bpp TF weather backgrounds (call on media loss; never touches TF).
void ui_weather_release_backgrounds(void);
/// 按当前预报与 TF 卡缓存同步今日 4bpp 背景（仅在非绘制路径调用）；命中热缓存零耗时，缺失自动回退内置 1bpp。
/// Sync today's 4bpp background from TF outside render(); hot-cache hit is O(1) and missing scenes fall back to 1bpp.
void ui_weather_sync(const app_weather_view_t *view, int64_t now);
/// 按需确保指定日（今日或明日）的 4bpp 背景已入缓存（点击切换日标签前调用，命中热缓存零耗时）。
/// Ensure the requested day's (today/tomorrow) 4bpp background is cached on demand (O(1) on cache hit).
void ui_weather_ensure_day(const app_weather_view_t *view, int64_t now, bool tomorrow);
/// 空闲阶段静默预热明日 4bpp 背景（仅在非绘制路径调用，避免阻塞首次进页）。
/// Quietly prefetch tomorrow's 4bpp background during idle ticks without blocking page entry.
void ui_weather_prefetch(const app_weather_view_t *view, int64_t now);
/// 轮询云端背景资源代次或今日/明日天气场景是否变化；若变化则同步缓存并返回 true 提示重绘。
/// Poll for weather background generation or scene changes; syncs cache and returns true if repaint is needed.
bool ui_weather_poll(const app_weather_view_t *view, int64_t now);
/// 宿主可测试的无硬件 8 位灰度装载接口：经 E0470 色调曲线与 4x4 有序抖动压入指定场景 4bpp 槽位。
/// Host-testable loader: applies E0470 tone curve + 4x4 Bayer dither to a 684x472 gray8 image into the scene cache.
bool ui_weather_set_scene_gray8(weather_scene_t scene, const uint8_t *gray, int width, int height);
/// 绘制屏内天气组件区（兼容 684×472 及 Bento 2×2/2×1/1×2/1×1 四种尺寸）；不分配暂存，不访问 TF 卡，不改变天气状态。
/// Paint an on-screen weather region (legacy 684x472 or Bento 2x2/2x1/1x2/1x1) without scratch allocation, TF I/O or weather-state changes.
void ui_weather_draw(uint8_t *fb, EpdRect region, bool tomorrow, const app_weather_view_t *view, int64_t now);
/// 使用与绘制一致的组件区域，边界外不命中。/ Hit-test the same region as drawing, excluding its outer boundary.
ui_weather_action_t ui_weather_hit(EpdRect region, int x, int y);
