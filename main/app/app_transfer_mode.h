#pragma once
#include <app.h>

// The file manager uses this before opening Transfer to enter USB storage directly.
void app_transfer_request_usb_start(void);

// File manager opens the selected transfer mode directly, without the method picker.
void app_transfer_request_wifi_upload(void);
void app_transfer_request_hotspot_start(void);

// Settings uses this before opening Transfer to enter WiFi provisioning directly.
void app_transfer_request_wifi_setup(void);

// 联调构建从文件管理直达 CloudZao；不自动接收。
// Test builds open CloudZao directly from Files without starting a receive job.
void app_transfer_request_cloudzao(void);

/// 配网结束后返回发起请求的引导步骤。/ Return to the requesting setup step after provisioning.
void app_transfer_open_setup_wifi(app_ctx_t *ctx);
/// 只消费本次引导配网确认的成功事件，取消不算成功。/ Consume only a confirmed setup connection, not a cancelled return.
bool app_transfer_take_setup_wifi_success(void);

/// 打开本地双机同步。/ Open local reader-to-reader sync.
void app_transfer_request_reading_sync(void);

/// 打开小米听书 API Key 扫码配置引导页；auto_return 为真时保存/验证成功后自动返回。
/// Open the MiMo TTS API key QR setup guide; auto_return returns once saved/verified.
void app_transfer_open_tts_setup(app_ctx_t *ctx, bool auto_return_on_save);
/// 消费一次听书密钥配置完成事件（供阅读器自动切入播放器）。
/// Consume one completed TTS key setup event so the reader can open the player automatically.
bool app_transfer_take_tts_setup_saved(void);
