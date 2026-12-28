#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

/// 一帧缓冲对应 15 毫秒。/ One DMA buffer spans 15 ms.
enum { BOARD_SPEAKER_BLOCK = 240 };
/// 单个播放任务独占本机外放。/ The playback worker exclusively owns the speaker.
esp_err_t board_speaker_open(void);
/// 送入 16 kHz 单声道 PCM16，百分比音量。/ Feed mono PCM16 at 16 kHz with percent volume.
esp_err_t board_speaker_write(const int16_t *pcm, size_t count, unsigned volume);
/// 正常结束时排空 DMA，取消时立即静音。/ Drain DMA on completion or mute on cancellation.
void board_speaker_close(bool drain);

/// 供独占播放任务在失败后立即读取。/ Read from the owning playback task immediately after failure.
typedef enum {
    SPEAKER_AMP, SPEAKER_UART, SPEAKER_MODE, SPEAKER_I2S, SPEAKER_WRITE
} board_speaker_step_t;
board_speaker_step_t board_speaker_failed_step(void);
