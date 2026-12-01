/*
 * 中文：全局截屏保存与顶部非阻塞提示条接口；由单 UI 调度任务调用。
 * English: Global screenshot capture and non-blocking top toast control, called only by the UI task.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app.h"

#ifdef __cplusplus
extern "C" {
#endif

/// 按行提供 4bpp 灰度像素（高四位为左像素、低四位为右像素，0=黑、15=白）。
/// Supply one packed 4bpp grayscale row (high nibble left, low nibble right, 0=black, 15=white).
typedef bool (*app_screenshot_read_row_fn)(void *context, unsigned y, uint8_t *packed_4bpp_row);

/// 截屏结果码。/ Screenshot capture status.
typedef enum {
    APP_SCREENSHOT_OK = 0,         ///< 保存成功 / Saved
    APP_SCREENSHOT_ERR_NO_FB,      ///< 无可用帧缓冲 / Framebuffer unavailable
    APP_SCREENSHOT_ERR_USB_ACTIVE, ///< USB 传输占用 TF 卡 / USB MSC owns the card
    APP_SCREENSHOT_ERR_NO_CARD,    ///< TF 卡未插入或未挂载 / TF card not mounted
    APP_SCREENSHOT_ERR_IO,         ///< 目录创建、编码或写入失败 / Directory, encode or write error
} app_screenshot_result_t;

/// 将当前屏幕按逻辑方向编码为 4-bit 灰度 PNG 存入 /sdcard/pictures/screenshot/，随后震动并显示短暂提示条。
/// Capture the current rotated screen to /sdcard/pictures/screenshot/ as a 4-bit grayscale PNG, then pulse haptics and show a transient toast.
app_screenshot_result_t app_screenshot_capture(app_ctx_t *ctx);

/// 纯存储与命名入口：自动建目录、生成唯一文件名并原子落盘 PNG。
/// Storage/naming entry: create directories, pick a unique filename and atomically write the PNG.
app_screenshot_result_t app_screenshot_save_to_dir(const char *dir, unsigned width, unsigned height,
                                                   app_screenshot_read_row_fn read_row, void *context,
                                                   char *out_path, size_t out_cap);

/// 主循环空闲轮询：提示条超时后恢复底图并局部刷新。
/// Main-loop idle poll: restore the saved underlay and refresh locally once the toast expires.
void app_screenshot_toast_tick(app_ctx_t *ctx, const app_desc_t *current);

/// 重绘、切页、锁屏或覆盖层弹出前清理提示条；restore_fb=true 还原底图，refresh=true 同步局刷。
/// Dismiss the toast before repaint, navigation, lock or overlays; optionally restore the underlay and refresh locally.
void app_screenshot_toast_dismiss(app_ctx_t *ctx, bool restore_fb, bool refresh);

/// 顶部截屏提示条当前是否处于显示状态。/ Whether the transient screenshot toast is currently active.
bool app_screenshot_toast_active(void);

#ifdef __cplusplus
}
#endif
