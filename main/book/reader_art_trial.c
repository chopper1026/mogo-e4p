// 书源仍分轮独占，解码只读完整的私有副本。缓存只由主循环在预绘交还后更新。
// Keep source access exclusive by step. Decode a private copy. Only the UI updates the cache after paint handoff.
#include "reader_art_trial.h"
#include "reader_neighbor.h"
#include "book_source_internal.h"
#include "../services/memory_manager.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include <stdatomic.h>
#include <stdlib.h>

static struct {
    size_t chapter,encoded_size,packed_size;
    const char *path;
    re_img_key_t key;
    uint8_t *encoded,*pixels;
    bool png,ok;
    atomic_bool cancel;
    TaskHandle_t task;
    StaticSemaphore_t storage;
    SemaphoreHandle_t done;
} s_art;

static bool read_trial(bool (*cancelled)(void *),void *ctx) {
    const re_doc_t *doc=book_active_doc();
    if (!doc || doc->format!=RE_DOC_EPUB) return false;
    const re_work_guard_t guard={cancelled,ctx};
    re_doc_t trial=*doc;
    trial.guard=&guard;
    return book_epub_trial_raster(&trial,s_art.chapter,s_art.path,1024u*1024u,
                                   &s_art.encoded,&s_art.encoded_size,&s_art.png)==ESP_OK;
}

static bool art_cancelled(void *unused) {
    (void)unused;
    return atomic_load(&s_art.cancel);
}

static void decode_task(void *unused) {
    (void)unused;
    const uint16_t stride=(uint16_t)((s_art.key.width+1u)/2u);
    s_art.ok=reader_art_decode_buffer(s_art.encoded,s_art.encoded_size,s_art.png,s_art.key,
                                       s_art.pixels,stride,art_cancelled,NULL)==ESP_OK;
    xSemaphoreGive(s_art.done);
    for (;;) vTaskSuspend(NULL);
}

void reader_art_trial_cancel_read(void) {
    if (reader_neighbor_parked(read_trial)) reader_neighbor_cancel();
}

void reader_art_trial_collect(re_img_cache_t *cache,bool closing) {
    if (closing) reader_art_trial_cancel_read();
    if (!s_art.task) return;
    if (closing) {
        atomic_store(&s_art.cancel,true);
        while (xSemaphoreTake(s_art.done,portMAX_DELAY)!=pdTRUE) {}
    } else if (xSemaphoreTake(s_art.done,0)!=pdTRUE) return;
    vTaskDeleteWithCaps(s_art.task);
    s_art.task=NULL;
    // 解码期间前台可能已装入同图或占用空位。/ The foreground may have filled the slot or loaded the same art.
    if (closing || !s_art.ok || !re_img_cache_adopt_spare(cache,s_art.key,s_art.pixels,s_art.packed_size))
        (void)mm_free(s_art.pixels);
    s_art.pixels=NULL;
    s_art.encoded=NULL;
}

esp_err_t reader_art_trial_start(re_img_cache_t *cache,re_img_key_t key,size_t chapter,const char *path) {
    reader_art_trial_collect(cache,false);
    if (s_art.task) return ESP_ERR_NOT_FINISHED;
    re_img_view_t view;
    const bool hit=re_img_cache_find(cache,key,&view);
    const size_t bytes=(size_t)((key.width+1u)/2u)*key.height;
    if (hit || !re_img_cache_has_spare(cache,key) ||
        heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)<5u*1024u*1024u+bytes+(size_t)key.width*key.height) {
        reader_art_trial_cancel_read();
        return hit?ESP_OK:ESP_ERR_NO_MEM;
    }
    if (reader_neighbor_parked(read_trial) && (s_art.chapter!=chapter || s_art.path!=path ||
        s_art.key.resource!=key.resource || s_art.key.width!=key.width || s_art.key.height!=key.height ||
        s_art.key.variant!=key.variant)) reader_art_trial_cancel_read();
    if (!reader_neighbor_parked(read_trial)) {
        s_art.chapter=chapter;
        s_art.path=path;
        s_art.key=key;
    }
    const esp_err_t err=reader_neighbor_step(read_trial);
    if (err==ESP_ERR_NOT_FINISHED) return err;
    s_art.path=NULL;
    if (err!=ESP_OK) return err;
    // 启动后不再借用章节、书源、页面或字体。/ No chapter, source, page or font is borrowed after submission.
    s_art.packed_size=bytes;
    s_art.pixels=mm_alloc(MM_OWNER_READER,MM_POOL_PSRAM,bytes,_Alignof(max_align_t),3u*1024u*1024u);
    atomic_store(&s_art.cancel,false);
    if (!s_art.done) s_art.done=xSemaphoreCreateBinaryStatic(&s_art.storage);
    if (!s_art.pixels || !s_art.done || xTaskCreatePinnedToCoreWithCaps(decode_task,"book_art",20u*1024u,NULL,
            2,&s_art.task,1,MALLOC_CAP_SPIRAM)!=pdPASS) {
        s_art.task=NULL;
        free(s_art.encoded);
        s_art.encoded=NULL;
        (void)mm_free(s_art.pixels);
        s_art.pixels=NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
