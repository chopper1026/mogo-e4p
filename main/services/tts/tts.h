#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef enum {
    TTS_IDLE, TTS_WAIT_WIFI, TTS_LOADING, TTS_PLAYING, TTS_STOPPING, TTS_DONE,
    TTS_BAD_TEXT, TTS_WIFI_ERROR, TTS_SOURCE_ERROR, TTS_AUDIO_ERROR, TTS_NO_MEMORY,
    TTS_KEY_ERROR, TTS_LIMIT_ERROR, TTS_TIMEOUT,
    TTS_AMP_ERROR, TTS_UART_ERROR, TTS_MODE_TIMEOUT, TTS_I2S_ERROR,
    TTS_WRITE_TIMEOUT, TTS_WRITE_ERROR, TTS_AUDIO_NO_MEMORY
} tts_state_t;

/// 选择的音色在下一次朗读时生效。/ Voice selection applies to the next reading.
size_t tts_voice_count(void);
const char *tts_voice_label(size_t index);
unsigned tts_voice(void);
void tts_select_voice(unsigned index);
/// 每次增减 10 个百分点，播放中也可调节。/ Adjust in ten-point steps, including during playback.
void tts_adjust_volume(bool increase);
unsigned tts_volume(void);
tts_state_t tts_state(void);
bool tts_busy(void);
/// 从可见页开始，排版对象只在主任务访问。/ Start at the visible page. Layout stays on the UI task.
void tts_start(const char *text, size_t length);
/// 开始及翻页后各调用一次，无可预读页传 NULL,0。/ Offer once after start and each turn, NULL,0 if unavailable.
void tts_prefetch_page(const char *text,size_t length);
bool tts_turn_due(void);
void tts_page_advanced(const char *text,size_t length);
void tts_finish_book(void);
/// 立即请求静音和取消后续请求。/ Request mute and cancellation of subsequent requests.
void tts_stop(void);
