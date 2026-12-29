#pragma once
#include "common.h"
#include <assert.h>
#include <pthread.h>

// 保留一次提前到达的信号，合并重复唤醒。/ Retain one early signal and coalesce further notifications.
typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t ready;
    bool pending;
} StaticSemaphore_t;

static inline SemaphoreHandle_t xSemaphoreCreateBinaryStatic(StaticSemaphore_t *s) {
    assert(!pthread_mutex_init(&s->lock,NULL));
    assert(!pthread_cond_init(&s->ready,NULL));
    return s;
}
static inline int test_take(SemaphoreHandle_t handle,unsigned ticks) {
    StaticSemaphore_t *s=handle;
    assert(ticks==portMAX_DELAY);
    assert(!pthread_mutex_lock(&s->lock));
    while (!s->pending) assert(!pthread_cond_wait(&s->ready,&s->lock));
    s->pending=false;
    assert(!pthread_mutex_unlock(&s->lock));
    return pdTRUE;
}
static inline int test_give(SemaphoreHandle_t handle) {
    StaticSemaphore_t *s=handle;
    assert(!pthread_mutex_lock(&s->lock));
    s->pending=true;
    assert(!pthread_cond_signal(&s->ready));
    assert(!pthread_mutex_unlock(&s->lock));
    return pdTRUE;
}
#define xSemaphoreTake test_take
#define xSemaphoreGive test_give
