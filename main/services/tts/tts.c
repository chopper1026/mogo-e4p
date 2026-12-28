// 双路合成，按原文顺序交给单一播放器。/ Two synthesis workers, one ordered playback queue.
#include "tts.h"
#include "tts_provider.h"
#include "board_speaker.h"
#include "network_service.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <limits.h>
#ifdef ESP_PLATFORM
#include "freertos/idf_additions.h"
#endif
#include <stdlib.h>
#include <string.h>

#include "esp_wifi.h"
#include "esp_attr.h"

// 只在主任务改动排版。双槽的当前页在扬声器消费页尾前不会被重写。
// Layout stays on the UI task. A text slot is reusable only after the speaker reaches the page boundary.
enum { PAGE_LIMIT=16384, BLOCKS=2048, START_BLOCKS=500, RESUME_BLOCKS=333, TURN_LEAD=18,
       LANES=2, MAX_SAMPLES=64*16000 };
typedef struct { size_t length; char bytes[PAGE_LIMIT]; } page_t;
static EXT_RAM_BSS_ATTR page_t pages[2];
static atomic_uint supplied, offered;
static atomic_bool turn_due, book_end;
static unsigned visible;

typedef struct {
    unsigned count; // 零表示页尾。/ Zero marks a page boundary.
    int16_t samples[TTS_OUTPUT];
} pcm_block_t;

typedef struct session session_t;
typedef struct {
    session_t *owner;
    tts_clip_t input;
    int16_t *pcm;
    char text[TTS_PHRASE_BYTES];
    size_t length, split, copied;
    bool boundary;
    atomic_uint samples;
    atomic_bool run, quit, exited;
    tts_fetch_result_t result;
} lane_t;

struct session {
    char key[TTS_KEY_BYTES];
    unsigned voice;
    lane_t lane[LANES];
    atomic_bool waiting_page;
    pcm_block_t *queue;
    atomic_uint produced, consumed;
    atomic_bool prepared, finished, returned;
    atomic_int error;
};

static void *audio_alloc(size_t bytes) {
    return heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
}

static atomic_bool busy;
static atomic_bool cancel;
static atomic_bool abort_fetch;
static atomic_int state;
static unsigned voice;
static atomic_uint volume = 40;

bool tts_busy(void) { return atomic_load(&busy); }
tts_state_t tts_state(void) { return tts_busy() && atomic_load(&cancel) ? TTS_STOPPING : atomic_load(&state); }
unsigned tts_voice(void) { return voice; }
void tts_select_voice(unsigned index) {
    if (!tts_busy() && index<tts_voice_count()) {
        voice=index;
        atomic_store(&state,TTS_IDLE);
    }
}
unsigned tts_volume(void) { return atomic_load(&volume); }
void tts_adjust_volume(bool increase) {
    unsigned v=tts_volume();
    if (increase && v<100) atomic_store(&volume,v+10);
    if (!increase && v>0) atomic_store(&volume,v-10);
}
void tts_stop(void) { if (tts_busy()) atomic_store(&cancel,true); }
static bool cancelled(void) { return atomic_load(&cancel); }

static bool fetch_cancelled(void) { return cancelled() || atomic_load(&abort_fetch); }

static bool readable(const char *text,size_t length) {
    return text && length && length<=PAGE_LIMIT;
}

static void supply(unsigned index,const char *text,size_t length) {
    page_t *p=&pages[index%2];
    p->length=length;
    if (length) memcpy(p->bytes,text,length);
    atomic_store(&supplied,index+1);
}

void tts_prefetch_page(const char *text,size_t length) {
    if (tts_busy() && !cancelled() && !atomic_load(&book_end) &&
        atomic_load(&supplied)==visible+1 && readable(text,length))
        supply(visible+1,text,length);
    // 主任务已决定本页是否有相邻页，避免短页在预读前抢跑。
    // Publish the offer even if the layout has no eligible adjacent page.
    if (tts_busy()) atomic_store(&offered,visible+1);
}

bool tts_turn_due(void) {
    return tts_busy() && !cancelled() && atomic_load(&turn_due);
}

void tts_finish_book(void) {
    if (!tts_turn_due()) return;
    if (atomic_load(&supplied)>visible+1) { tts_stop(); return; }
    atomic_store(&book_end,true);
    atomic_store(&turn_due,false);
}

void tts_page_advanced(const char *text,size_t length) {
    if (!tts_turn_due()) return;
    ++visible;
    if ((length && !readable(text,length)) || atomic_load(&supplied)<visible) {
        tts_stop();
        return;
    }
    if (atomic_load(&supplied)==visible) supply(visible,text,length);
    else {
        // 换章或排版变更时绝不能播放不匹配的预读页。/ Never play stale text after a layout change.
        page_t *p=&pages[visible%2];
        if (p->length!=length || (length && memcmp(p->bytes,text,length))) {
            tts_stop();
            return;
        }
    }
    atomic_store(&turn_due,false);
}

static bool append_pcm(const int16_t *pcm,size_t count,void *ctx) {
    session_t *job=ctx;
    if (count>TTS_OUTPUT) return false;
    unsigned n=atomic_load(&job->produced);
    while (n-atomic_load(&job->consumed)>=BLOCKS) {
        if (cancelled() || atomic_load(&job->error)) return false;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (cancelled() || atomic_load(&job->error)) return false;
    pcm_block_t *block=&job->queue[n%BLOCKS];
    block->count=count;
    if (count) memcpy(block->samples,pcm,count*sizeof(*pcm));
    atomic_store(&job->produced,n+1);
    return true;
}

static tts_state_t audio_error(esp_err_t err) {
    if (err==ESP_ERR_NO_MEM) return TTS_AUDIO_NO_MEMORY;
    switch (board_speaker_failed_step()) {
        case SPEAKER_AMP: return TTS_AMP_ERROR;
        case SPEAKER_UART: return TTS_UART_ERROR;
        case SPEAKER_MODE: return TTS_MODE_TIMEOUT;
        case SPEAKER_I2S: return TTS_I2S_ERROR;
        case SPEAKER_WRITE: return err==ESP_ERR_TIMEOUT ? TTS_WRITE_TIMEOUT : TTS_WRITE_ERROR;
        default: return TTS_AUDIO_ERROR;
    }
}

// 拼齐 15 ms 的 DMA 块。句子边界不插静音，也不关闭功放。
// Feed full 15 ms DMA blocks without padding or cycling the amplifier at sentence boundaries.
static void player(void *arg) {
    session_t *job=arg;
    unsigned n=0,threshold=START_BLOCKS,signalled=UINT_MAX;
    int16_t tail[BOARD_SPEAKER_BLOCK];
    size_t used=0;
    bool opened=false;
    esp_err_t err=ESP_OK;
    // 发送付费请求前落实 DMA 分配。首次写入才开启功放。
    // Reserve the DMA channel before any billable POST. The amplifier stays muted until the first write.
    if (cancelled()) goto close;
    err=board_speaker_open();
    if (err!=ESP_OK) goto failed;
    opened=true;
    atomic_store(&job->prepared,true);
    while (!cancelled()) {
        bool finished=atomic_load(&job->finished);
        unsigned available=atomic_load(&job->produced)-n;
        if (!available && finished) break;
        if (!available && !threshold) {
            threshold=RESUME_BLOCKS;
        }
        if (!finished && available<threshold && !atomic_load(&job->waiting_page)) {
            atomic_store(&state,TTS_LOADING);
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        if (!available) { vTaskDelay(pdMS_TO_TICKS(10)); continue; }
        threshold=0;
        // 提前约 0.4 秒通知界面。已确认的翻页标记不排空 DMA，也不插入静音。
        // Give the UI a short lead. An acknowledged boundary does not drain or pad the DMA stream.
        if (signalled==UINT_MAX && (n || !job->queue[n%BLOCKS].count)) {
            for (unsigned i=0;i<available && i<=TURN_LEAD;++i) {
                if (job->queue[(n+i)%BLOCKS].count) continue;
                signalled=n+i;
                atomic_store(&turn_due,true);
                break;
            }
        }
        pcm_block_t *block=&job->queue[n%BLOCKS];
        if (!block->count) {
            while (atomic_load(&turn_due) && !cancelled()) vTaskDelay(pdMS_TO_TICKS(10));
            signalled=UINT_MAX;
        } else {
            atomic_store(&state,TTS_PLAYING);
            const int16_t *p=block->samples;
            size_t left=block->count;
            while (left) {
                size_t take=BOARD_SPEAKER_BLOCK-used;
                if (take>left) take=left;
                memcpy(tail+used,p,take*sizeof(*p));
                p+=take;
                left-=take;
                used+=take;
                if (used==BOARD_SPEAKER_BLOCK) {
                    if (cancelled()) goto close;
                    err=board_speaker_write(tail,used,tts_volume());
                    if (err!=ESP_OK) goto failed;
                    used=0;
                }
            }
        }
        atomic_store(&job->consumed,++n);
    }
    if (used && !cancelled() && (err=board_speaker_write(tail,used,tts_volume()))!=ESP_OK) goto failed;
    goto close;
failed:
    atomic_store(&job->error,audio_error(err));
    atomic_store(&abort_fetch,true);
close:
    if (opened) board_speaker_close(!cancelled() && !atomic_load(&job->error));
    atomic_store(&job->returned,true);
    vTaskDeleteWithCaps(NULL);
}

// 每路只有一个写者。先发布已完成的采样数，任务返回后才能复用文本和缓冲。
// Each worker publishes immutable sample prefixes. Reuse a slot only after the task releases it.
static bool stage_pcm(const int16_t *pcm,size_t count,void *ctx) {
    lane_t *lane=ctx;
    unsigned n=atomic_load(&lane->samples);
    if (fetch_cancelled() || count>MAX_SAMPLES-n) return false;
    memcpy(lane->pcm+n,pcm,count*sizeof(*pcm));
    atomic_store(&lane->samples,n+count);
    return true;
}

static void synth(void *arg) {
    lane_t *lane=arg;
    session_t *job=lane->owner;
    while (!atomic_load(&lane->quit)) {
        if (!atomic_load(&lane->run)) { vTaskDelay(pdMS_TO_TICKS(20)); continue; }
        lane->result=tts_fetch(job->key,job->voice,lane->text,lane->length,&lane->input,fetch_cancelled);
        atomic_store(&lane->run,false);
    }
    atomic_store(&lane->exited,true);
    vTaskDeleteWithCaps(NULL);
}

typedef struct { unsigned page; size_t pos; } cursor_t;
typedef enum { PLAN_WAIT, PLAN_READY, PLAN_INVALID } plan_t;

static plan_t plan_phrase(lane_t *lane,cursor_t *cursor) {
    unsigned page=cursor->page;
    unsigned ready=atomic_load(&offered);
    if (!ready || page>=atomic_load(&supplied)) return PLAN_WAIT;
    const page_t *p=&pages[page%2];
    size_t pos=cursor->pos;
    while (pos<p->length && (unsigned char)p->bytes[pos]<=32) ++pos;
    size_t remain=p->length-pos;
    size_t len=tts_phrase(p->bytes+pos,remain);
    if ((!len && remain) || len>sizeof(lane->text)) return PLAN_INVALID;
    bool end=len==remain;
    // 已预读页最后一句等待它成为可见页，届时才知道能否续接下一页。
    // Hold back the final phrase of an ahead page until its own successor is known.
    if (end && page>=ready && !tts_sentence_complete(p->bytes+pos,len)) return PLAN_WAIT;
    size_t extra=0;
    if (len && end && atomic_load(&supplied)>page+1) {
        const page_t *next=&pages[(page+1)%2];
        extra=tts_continuation(p->bytes+pos,len,next->bytes,next->length);
        if (extra>sizeof(lane->text)-len) return PLAN_INVALID;
        memcpy(lane->text+len,next->bytes,extra);
    }
    memcpy(lane->text,p->bytes+pos,len);
    lane->length=len+extra;
    lane->split=extra ? len : 0;
    lane->boundary=end;
    lane->copied=0;
    lane->result=TTS_FETCH_OK;
    atomic_store(&lane->samples,0);
    if (end) { ++cursor->page; cursor->pos=extra; }
    else cursor->pos=pos+len;
    return PLAN_READY;
}

// MiMo 不返回逐字时间。跨页句子一次合成，文字比例仅用于画面切换，不切开声音。
// No word timings are available. Estimate a display marker only, without splitting synthesis or PCM.
static size_t turn_sample(const lane_t *lane,size_t samples) {
    size_t left=0,total=0;
    for (size_t i=0;i<lane->length;++i) {
        if (((unsigned char)lane->text[i]&0xc0)==0x80 || (unsigned char)lane->text[i]<=32) continue;
        ++total;
        if (i<lane->split) ++left;
    }
    return total ? samples*left/total : samples;
}

static tts_state_t fetch_pages(session_t *job) {
    cursor_t cursor={0};
    unsigned head=0,tail=0;
    while (!fetch_cancelled()) {
        while (tail-head<LANES && !fetch_cancelled() &&
               atomic_load(&job->produced)-atomic_load(&job->consumed)<BLOCKS-START_BLOCKS) {
            lane_t *lane=&job->lane[tail%LANES];
            plan_t plan=plan_phrase(lane,&cursor);
            if (plan==PLAN_INVALID) return TTS_BAD_TEXT;
            if (plan==PLAN_WAIT) break;
            atomic_store(&job->waiting_page,false);
            ++tail;
            if (lane->length) {
                atomic_store(&lane->run,true);
            }
        }
        if (head==tail) {
            if (atomic_load(&book_end)) return TTS_DONE;
            atomic_store(&job->waiting_page,true);
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        lane_t *lane=&job->lane[head%LANES];
        bool done=!atomic_load(&lane->run);
        size_t end=atomic_load(&lane->samples);
        if (done && lane->result!=TTS_FETCH_OK) {
            if (lane->result==TTS_FETCH_TIMEOUT) return TTS_TIMEOUT;
            if (lane->result==TTS_FETCH_KEY) return TTS_KEY_ERROR;
            if (lane->result==TTS_FETCH_LIMIT) return TTS_LIMIT_ERROR;
            return TTS_SOURCE_ERROR;
        }
        // 普通片段边收边送。跨页片段拿到时长后再放入显示标记。
        // Stream ordinary phrases. Cross-page speech needs a duration to place the display marker.
        if (!done && (lane->split || end==lane->copied)) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        size_t mark=lane->split ? turn_sample(lane,end) : end;
        while (lane->copied<end) {
            if (lane->split && lane->copied>=mark) {
                if (!append_pcm(NULL,0,job)) return TTS_DONE;
                lane->boundary=false;
                lane->split=0;
            }
            size_t n=end-lane->copied;
            if (n>TTS_OUTPUT) n=TTS_OUTPUT;
            if (!append_pcm(lane->pcm+lane->copied,n,job)) return TTS_DONE;
            lane->copied+=n;
        }
        if (done) {
            if (lane->boundary && !append_pcm(NULL,0,job)) return TTS_DONE;
            ++head;
        }
    }
    return TTS_DONE;
}

static void run_session(void *arg) {
    session_t *job=arg;
    network_lease_t lease={0};
    wifi_ps_type_t previous_ps=WIFI_PS_MIN_MODEM;
    bool restore_ps=false;
    unsigned workers=0;
    tts_state_t result=TTS_NO_MEMORY;
    if (!tts_load_key(job->key)) { result=TTS_KEY_ERROR; goto cleanup; }
    job->queue=audio_alloc(BLOCKS*sizeof(*job->queue));
    if (!job->queue) goto cleanup;
    for (unsigned i=0;i<LANES;++i) {
        lane_t *lane=&job->lane[i];
        lane->owner=job;
        lane->input.capacity=sizeof(lane->input.stream->line);
        lane->input.data=audio_alloc(lane->input.capacity);
        lane->input.stream=audio_alloc(sizeof(*lane->input.stream));
        lane->pcm=audio_alloc(sizeof(*lane->pcm)*MAX_SAMPLES);
        if (!lane->input.data || !lane->input.stream || !lane->pcm) goto cleanup;
        lane->input.sink=stage_pcm;
        lane->input.context=lane;
    }
    result=TTS_WIFI_ERROR;
    if (cancelled() || network_service_acquire(NETWORK_USE_TTS_WIFI,&lease)!=ESP_OK ||
        !network_service_wait_ready_cancelable(&lease,16000,cancelled)) goto cleanup;
    // 只在听书期间关闭无线省电，减少接收间歇。/ Restore radio power saving on all exits.
    restore_ps=esp_wifi_get_ps(&previous_ps)==ESP_OK && esp_wifi_set_ps(WIFI_PS_NONE)==ESP_OK;
    result=TTS_NO_MEMORY;
    if (cancelled()) goto cleanup;
    for (;workers<LANES;++workers) {
        if (xTaskCreateWithCaps(synth,"tts_fetch",20480,&job->lane[workers],4,NULL,MALLOC_CAP_SPIRAM)!=pdPASS) goto cleanup;
    }
    if (xTaskCreatePinnedToCoreWithCaps(player,"tts_audio",12288,job,9,NULL,1,MALLOC_CAP_SPIRAM)!=pdPASS) goto cleanup;
    while (!atomic_load(&job->prepared) && !atomic_load(&job->returned) && !cancelled())
        vTaskDelay(pdMS_TO_TICKS(10));
    result=atomic_load(&job->prepared) ? fetch_pages(job) : TTS_DONE;
    atomic_store(&job->finished,true);
    atomic_store(&abort_fetch,true);
    while (!atomic_load(&job->returned)) vTaskDelay(pdMS_TO_TICKS(20));
    if (atomic_load(&job->error)) result=atomic_load(&job->error);
cleanup:
    atomic_store(&abort_fetch,true);
    for (unsigned i=0;i<workers;++i) atomic_store(&job->lane[i].quit,true);
    for (unsigned i=0;i<workers;++i)
        while (!atomic_load(&job->lane[i].exited)) vTaskDelay(pdMS_TO_TICKS(10));
    if (restore_ps) (void)esp_wifi_set_ps(previous_ps);
    if (lease.active) network_service_release(&lease);
    free(job->queue);
    tts_clear_key(job->key);
    for (unsigned i=0;i<LANES;++i) {
        free(job->lane[i].pcm);
        free(job->lane[i].input.stream);
        free(job->lane[i].input.data);
    }
    free(job);
    atomic_store(&state,cancelled()?TTS_IDLE:result);
    atomic_store(&busy,false);
    vTaskDelete(NULL);
}

void tts_start(const char *text,size_t length) {
    if (tts_busy()) return;
    if (!readable(text,length)) { atomic_store(&state,TTS_BAD_TEXT); return; }
    session_t *job=calloc(1,sizeof(*job));
    if (!job) { atomic_store(&state,TTS_NO_MEMORY); return; }
    atomic_store(&abort_fetch,false);
    job->voice=voice;
    visible=0;
    atomic_store(&offered,0);
    atomic_store(&turn_due,false);
    atomic_store(&book_end,false);
    supply(0,text,length);
    atomic_store(&cancel,false);
    atomic_store(&state,TTS_WAIT_WIFI);
    atomic_store(&busy,true);
    if (xTaskCreate(run_session,"tts_source",8192,job,4,NULL)!=pdPASS) {
        free(job);
        atomic_store(&state,TTS_NO_MEMORY);
        atomic_store(&busy,false);
    }
}
