// 只在冷却期结束且有任务时创建低优先级工作者，空闲不轮询、不常驻任务栈。
// Create a low-priority worker on demand after backoff. No polling or retained task stack at idle.
#include "reader_writer.h"
#include <stdatomic.h>
#include <stdint.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

typedef struct {
    StaticSemaphore_t storage;
    SemaphoreHandle_t done;
    void (*run)(void);
    void (*finish)(void);
    int64_t retry_us;
    atomic_uint resume_ms;
    atomic_bool paused;
    _Atomic(TaskHandle_t) owner;
} writer_t;

static writer_t s_writers[READER_WRITE_COUNT];

// 覆盖常规扫描；正文出屏时立即解除，缺帧时限时兜底。/ Cover an ordinary scan and clear on presentation. Bound a missing-frame wait.
enum { TURN_GRACE_MS = 1500 };

void reader_writer_turn(bool active) {
    unsigned until = active ? (unsigned)(esp_timer_get_time() / 1000) + TURN_GRACE_MS : 0;
    for (unsigned i = 0; i < READER_WRITE_COUNT; ++i) {
        writer_t *writer = &s_writers[i];
        atomic_store(&writer->resume_ms, until);
    }
}

static bool turn_active(writer_t *writer) {
    const unsigned until = atomic_load(&writer->resume_ms);
    if (!until) return false;
    const unsigned left = until - (unsigned)(esp_timer_get_time() / 1000);
    return left && left <= TURN_GRACE_MS;
}

bool reader_writer_card_pause_requested(void) {
    writer_t *card = &s_writers[READER_WRITE_CARD];
    return turn_active(card) && atomic_load(&card->owner) == xTaskGetCurrentTaskHandle();
}

bool reader_writer_card_running(void) {
    writer_t *card = &s_writers[READER_WRITE_CARD];
    return atomic_load(&card->owner) != NULL && !atomic_load(&card->paused);
}

bool reader_writer_card_busy(void) {
    writer_t *card = &s_writers[READER_WRITE_CARD];
    return atomic_load(&card->owner) != NULL || turn_active(card);
}

void reader_writer_yield(reader_write_target_t target) {
    if ((unsigned)target >= READER_WRITE_COUNT) return;
    writer_t *writer = &s_writers[target];
    // 同步路径也会复用文件读写函数，只能让实际写入线程等待。/ Shared file helpers must never pause a synchronous caller.
    if (atomic_load(&writer->owner) != xTaskGetCurrentTaskHandle() || !turn_active(writer)) return;
    atomic_store(&writer->paused, true);
    do { vTaskDelay(1); } while (turn_active(writer));
    atomic_store(&writer->paused, false);
}

static void write_snapshot(void *arg) {
    writer_t *writer = arg;
    atomic_store(&writer->owner, xTaskGetCurrentTaskHandle());
    reader_writer_yield((reader_write_target_t)(writer - s_writers));
    writer->run();
    atomic_store(&writer->owner, NULL);
    // 交还后不再触碰通道或快照。/ Do not touch the slot or snapshot after returning ownership.
    xSemaphoreGive(writer->done);
    vTaskDelete(NULL);
}

bool reader_writer_start(reader_write_target_t target, void (*run)(void), void (*finish)(void)) {
    if ((unsigned)target >= READER_WRITE_COUNT || !run || !finish) return false;
    writer_t *writer = &s_writers[target];
    if (writer->finish || esp_timer_get_time() < writer->retry_us) return false;
    if (!writer->done) writer->done = xSemaphoreCreateBinaryStatic(&writer->storage);
    writer->run = run;
    writer->finish = finish;
    // 内置栈允许在 Flash 关缓存期间运行。优先级低于触摸采样 (4) 和同章预绘 (3)。
    // An internal stack is required for flash cache-off sections. Yield to touch (4) and page prefetch (3).
    const char *name = target == READER_WRITE_FLASH ? "read_flash" : "read_card";
    if (writer->done && xTaskCreatePinnedToCore(write_snapshot, name, 8192, writer, 1, NULL, 1) == pdPASS)
        return true;
    writer->finish = NULL;
    writer->retry_us = esp_timer_get_time() + 1000000;
    return false;
}

bool reader_writer_collect(reader_write_target_t target, bool wait) {
    if ((unsigned)target >= READER_WRITE_COUNT) return false;
    writer_t *writer = &s_writers[target];
    if (!writer->finish) return true;
    if (wait) atomic_store(&writer->resume_ms, 0);
    if (xSemaphoreTake(writer->done, wait ? portMAX_DELAY : 0) != pdTRUE) return false;
    void (*finish)(void) = writer->finish;
    writer->finish = NULL;
    finish();
    return true;
}
