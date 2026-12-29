// 只在两轮 UI 之间推进一次。让路时保留解压窗口、解析栈和未封装的候选，不持有文件锁。
// Run one step between UI ticks. Park with private inflater, parser and candidate state, never a file lock.
#include "reader_neighbor.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"

enum { NEIGHBOR_STEP_US=4000 };

static struct {
    StaticSemaphore_t handoff_storage,resume_storage;
    SemaphoreHandle_t returned,resume;
    TaskHandle_t task;
    reader_neighbor_job_t build;
    int64_t deadline;
    bool stop;
    esp_err_t result;
} s_job;

// 专用信号量转交书源和字体，不与读卡驱动等可能使用的任务通知共用通道。
// Use dedicated semaphores to hand off the source and fonts. Drivers can still use task notifications.
static void wait_for(SemaphoreHandle_t event) {
    while (xSemaphoreTake(event,portMAX_DELAY)!=pdTRUE) {}
}

static bool checkpoint(void *unused) {
    (void)unused;
    if (!s_job.stop && esp_timer_get_time()>=s_job.deadline) {
        xSemaphoreGive(s_job.returned);
        wait_for(s_job.resume);
    }
    return s_job.stop;
}

static void neighbor_task(void *unused) {
    (void)unused;
    const bool ready=s_job.build(checkpoint,NULL);
    s_job.result=ready?ESP_OK:ESP_FAIL;
    xSemaphoreGive(s_job.returned);
    // 由 UI 归还外部任务栈，不再分配自删清理任务。/ Let the UI reclaim the external stack without allocating a cleanup task.
    for (;;) vTaskSuspend(NULL);
}

static esp_err_t grant(reader_neighbor_job_t build,bool stop) {
    s_job.stop=stop;
    s_job.deadline=esp_timer_get_time()+NEIGHBOR_STEP_US;
    if (!s_job.task) {
        if (!s_job.returned) s_job.returned=xSemaphoreCreateBinaryStatic(&s_job.handoff_storage);
        if (!s_job.resume) s_job.resume=xSemaphoreCreateBinaryStatic(&s_job.resume_storage);
        s_job.build=build;
        s_job.result=ESP_ERR_NOT_FINISHED;
        if (!s_job.returned || !s_job.resume || xTaskCreatePinnedToCoreWithCaps(neighbor_task,"book_neighbor",20u*1024u,NULL,
                2,&s_job.task,1,MALLOC_CAP_SPIRAM)!=pdPASS) {
            s_job.task=NULL;
            return ESP_ERR_NO_MEM;
        }
    } else xSemaphoreGive(s_job.resume);
    wait_for(s_job.returned);
    if (s_job.result!=ESP_ERR_NOT_FINISHED) {
        vTaskDeleteWithCaps(s_job.task);
        s_job.task=NULL;
    }
    return s_job.result;
}

esp_err_t reader_neighbor_step(reader_neighbor_job_t build) {
    if (!build || (s_job.task && build!=s_job.build)) return ESP_ERR_INVALID_STATE;
    return grant(build,false);
}

bool reader_neighbor_parked(reader_neighbor_job_t build) {
    return s_job.task && s_job.build==build;
}

void reader_neighbor_cancel(void) {
    if (s_job.task) (void)grant(s_job.build,true);
}
