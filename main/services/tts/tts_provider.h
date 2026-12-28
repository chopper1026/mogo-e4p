#pragma once
#include "tts_audio.h"

// 整次朗读共用，行末另留 NUL，接收区独立对齐。/ Reuse throughout playback with separate aligned input.
typedef struct {
    char line[128*1024+1];
    _Alignas(4) char rx[4096];
} tts_stream_buffer_t;

typedef struct {
    uint8_t *data;   ///< 调用方提供的 PCM 缓冲 / Caller-owned PCM buffer
    size_t capacity; ///< 字节上限 / Byte limit
    size_t size;     ///< 成功时写入字节数 / Bytes on success
    tts_stream_buffer_t *stream;
    tts_sink_t sink;  ///< 流式送样，留空时保留完整音频 / Emit PCM incrementally or retain the full clip if unset.
    void *context;
} tts_clip_t;

typedef enum {
    TTS_FETCH_OK,     ///< 完整音频 / Complete clip
    TTS_FETCH_KEY,    ///< 未配置或凭据无效 / Missing or invalid credential
    TTS_FETCH_LIMIT,  ///< 余额或限流 / Balance or rate limit
    TTS_FETCH_TIMEOUT, ///< 响应超时 / Response timeout
    TTS_FETCH_FAILED  ///< 网络或响应错误 / Transport or response error
} tts_fetch_result_t;

enum { TTS_CLIP_BYTES = 1920*1024, TTS_KEY_BYTES = 256 };
/// 从插入的卡上读取个人密钥。/ Read the personal credential from the inserted card.
bool tts_load_key(char key[TTS_KEY_BYTES]);
/// 清理本次会话的凭据。/ Clear the session credential.
void tts_clear_key(char key[TTS_KEY_BYTES]);
/// 按用户选择合成一句。只访问小米，不重发。/ Synthesize one phrase via MiMo without replay.
tts_fetch_result_t tts_fetch(const char *key, unsigned voice, const char *text, size_t length,
                             tts_clip_t *out, bool (*cancelled)(void));
