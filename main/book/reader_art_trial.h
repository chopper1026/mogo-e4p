// 相邻章插图的预读、私有解码和交还。/ Neighbor art reads, private decode and handoff.
#pragma once
#include "../reader_engine/re_img_cache.h"

/// 消耗编码缓冲（每条路径都释放），仅写调用方的私有像素。/ Consume the encoded buffer on every path, writing only private pixels.
esp_err_t reader_art_decode_buffer(uint8_t *encoded,size_t encoded_size,bool png,re_img_key_t key,
                                   uint8_t *dest,uint16_t stride,bool (*cancelled)(void *),void *ctx);
/// 主循环每次最多授予一轮书源，提交解码或命中后返回成功。/ Grant one read step per UI tick. Succeed on a hit or submission.
esp_err_t reader_art_trial_start(re_img_cache_t *cache,re_img_key_t key,size_t chapter,const char *path);
/// 仅撤销挂起的插图读，不影响独立解码或文字试排。/ Cancel just a parked art read, leaving private decode and typesetting alone.
void reader_art_trial_cancel_read(void);
/// 交还期间仅关书可等解码结束，普通翻页只接收已经完成的结果。/ Only close waits for decode. Normal turns take completed work only.
void reader_art_trial_collect(re_img_cache_t *cache,bool closing);
