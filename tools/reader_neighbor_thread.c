// 宿主用真实线程执行固件试排任务，授予可早于等待，超时点可复现。
// Exercise the firmware job on real threads with latched semaphores and reproducible deadlines.
#include "sdkconfig.h"
#include "esp_heap_caps.h"
#include <assert.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { pdPASS=1, pdTRUE=1, portMAX_DELAY=999999 };
typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t changed;
    bool posted;
} StaticSemaphore_t,*SemaphoreHandle_t;
static SemaphoreHandle_t xSemaphoreCreateBinaryStatic(StaticSemaphore_t *s) {
    assert(!pthread_mutex_init(&s->mutex,NULL) && !pthread_cond_init(&s->changed,NULL));
    return s;
}
static void xSemaphoreGive(SemaphoreHandle_t s) {
    pthread_mutex_lock(&s->mutex);
    assert(!s->posted);
    s->posted=true;
    pthread_cond_signal(&s->changed);
    pthread_mutex_unlock(&s->mutex);
}
static int xSemaphoreTake(SemaphoreHandle_t s,int timeout) {
    assert(!timeout || timeout==portMAX_DELAY);
    pthread_mutex_lock(&s->mutex);
    if (!timeout && !s->posted) { pthread_mutex_unlock(&s->mutex); return 0; }
    while (!s->posted) pthread_cond_wait(&s->changed,&s->mutex);
    s->posted=false;
    pthread_mutex_unlock(&s->mutex);
    return pdTRUE;
}

typedef struct task {
    pthread_t thread;
    void (*run)(void *);
} *TaskHandle_t;
static _Thread_local TaskHandle_t current;
static void *entry(void *ctx) {
    current=ctx;
    current->run(NULL);
    return NULL;
}
bool neighbor_deny_task;
unsigned neighbor_workers,neighbor_starts;
static int xTaskCreatePinnedToCoreWithCaps(void (*run)(void *),const char *name,int stack,void *arg,
                                          unsigned priority,TaskHandle_t *out,int core,int caps) {
    assert(!current && neighbor_workers<2 && !arg && (!strcmp(name,"book_neighbor") || !strcmp(name,"book_art")) && stack>=16384);
    assert(core==1 && priority<3 && caps==MALLOC_CAP_SPIRAM);
    if (neighbor_deny_task) return 0;
    TaskHandle_t task=calloc(1,sizeof(*task));
    assert(task);
    ++neighbor_starts;
    ++neighbor_workers;
    task->run=run;
    *out=task;
    assert(!pthread_create(&task->thread,NULL,entry,task));
    return pdPASS;
}
static void vTaskSuspend(TaskHandle_t task) {
    assert(current && !task);
    pthread_exit(NULL);
}
static void vTaskDeleteWithCaps(TaskHandle_t task) {
    assert(!current && task && neighbor_workers);
    assert(!pthread_join(task->thread,NULL));
    free(task);
    --neighbor_workers;
}

#include "esp_timer.h"
#define esp_timer_get_time neighbor_clock
static int64_t neighbor_clock(void) {
    // 每次读取推进 125 微秒，复现相同的让路边界。/ Advance 125 us per read for repeatable yield boundaries.
    static int64_t ticks;
    return ticks+=125;
}
#include "book/reader_neighbor.c"
#include "book/reader_art_trial.c"
