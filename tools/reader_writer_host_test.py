#!/usr/bin/env python3
"""用两个可阻塞的真实线程验证后台写入和书位队列。/ Exercise the real writer and checkpoint queue with two gated threads."""
from pathlib import Path
import subprocess
import tempfile
from run_reader_baseline import toolchain

ROOT = Path(__file__).resolve().parents[1]
UNIT = r'''
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "reader_writer.h"

#define pdTRUE 1
#define pdPASS 1
#define portMAX_DELAY 999999
typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t changed;
    bool posted;
} StaticSemaphore_t, *SemaphoreHandle_t;

static SemaphoreHandle_t xSemaphoreCreateBinaryStatic(StaticSemaphore_t *s) {
    assert(!pthread_mutex_init(&s->mutex, NULL) && !pthread_cond_init(&s->changed, NULL));
    s->posted = false;
    return s;
}
static void xSemaphoreGive(SemaphoreHandle_t s) {
    pthread_mutex_lock(&s->mutex);
    assert(!s->posted);
    s->posted = true;
    pthread_cond_broadcast(&s->changed);
    pthread_mutex_unlock(&s->mutex);
}
static unsigned waits;
static int xSemaphoreTake(SemaphoreHandle_t s, int timeout) {
    pthread_mutex_lock(&s->mutex);
    if (timeout) ++waits;
    while (timeout && !s->posted) pthread_cond_wait(&s->changed, &s->mutex);
    bool ok = s->posted;
    if (ok) s->posted = false;
    pthread_mutex_unlock(&s->mutex);
    return ok;
}

static pthread_t ui;
static bool fail_create;
static unsigned attempts;
typedef void *TaskHandle_t;
static _Thread_local unsigned token;
static TaskHandle_t xTaskGetCurrentTaskHandle(void) { return &token; }
static atomic_llong now_us;
static atomic_uint pauses;
static void vTaskDelay(unsigned ticks) {
    assert(!pthread_equal(ui,pthread_self()) && ticks);
    atomic_fetch_add(&now_us, ticks*1000);
    ++pauses;
}
static int64_t esp_timer_get_time(void) { return now_us; }
typedef struct {
    pthread_t thread;
    void (*run)(void *);
    void *arg;
    StaticSemaphore_t entered, resume;
} lane_t;
static lane_t lanes[READER_WRITE_COUNT];

static void *task_entry(void *arg) {
    lane_t *lane = arg;
    lane->run(lane->arg);
    return NULL;
}
static int xTaskCreatePinnedToCore(void (*run)(void *), const char *name, int stack,
                                   void *arg, int priority, void *out, int core) {
    assert(core == 1 && priority == 1 && stack >= 8192 && !out && pthread_equal(ui,pthread_self()));
    ++attempts;
    if (fail_create) return 0;
    lane_t *lane = &lanes[!strcmp(name, "read_flash") ? READER_WRITE_FLASH : READER_WRITE_CARD];
    lane->run = run;
    lane->arg = arg;
    assert(!pthread_create(&lane->thread, NULL, task_entry, lane));
    return pdPASS;
}
static void vTaskDelete(void *task) { assert(!task && !pthread_equal(ui,pthread_self())); }

#include "reader_writer.c"
#include "reader_progress_queue.c"

static atomic_uint revision;
static const char *book = "/sdcard/books/slow.txt";
static unsigned completed, card_done;
static uint32_t saved;
static void stall(reader_write_target_t target) {
    assert(!pthread_equal(ui,pthread_self()));
    lane_t *lane = &lanes[target];
    xSemaphoreGive(&lane->entered);
    pthread_mutex_lock(&lane->resume.mutex);
    while (!lane->resume.posted) pthread_cond_wait(&lane->resume.changed, &lane->resume.mutex);
    lane->resume.posted = false;
    pthread_mutex_unlock(&lane->resume.mutex);
}
static void write_card(void) {
    stall(READER_WRITE_CARD);
    assert(reader_writer_card_pause_requested());
    reader_writer_yield(READER_WRITE_CARD);
    assert(!reader_writer_card_pause_requested());
}
static void finish_card(void) { assert(pthread_equal(ui,pthread_self())); ++card_done; }
static void checkpoint_done(bool ok) { assert(ok && pthread_equal(ui,pthread_self())); ++completed; }
struct book_progress_watch { int valid; };
static struct book_progress_watch watch;
book_progress_watch_t *book_progress_watch_create(const char *path) { assert(!strcmp(path,book));return &watch; }
void book_progress_watch_destroy(book_progress_watch_t *w) { assert(w == &watch); }
bool book_progress_watch_invalidated(const book_progress_watch_t *w) { assert(w == &watch);return false; }
uint32_t book_progress_revision(void) { return atomic_load(&revision); }
esp_err_t book_progress_save_idle(const char *path,const book_progress_t *p,bool reopen) {
    (void)reopen;
    assert(!strcmp(path,book));
    stall(READER_WRITE_FLASH);
    saved = p->byte_off;
    ++revision;
    return ESP_OK;
}
esp_err_t book_progress_save(const char *path,const book_progress_t *p) { (void)path;(void)p;abort(); }
esp_err_t book_progress_save_reopen(const char *path,const book_progress_t *p) { (void)path;(void)p;abort(); }
esp_err_t book_progress_set_last_path(const char *path) { assert(!strcmp(path,book));return ESP_OK; }

int main(void) {
    ui = pthread_self();
    for (unsigned i=0;i<READER_WRITE_COUNT;++i) {
        xSemaphoreCreateBinaryStatic(&lanes[i].entered);
        xSemaphoreCreateBinaryStatic(&lanes[i].resume);
    }
    assert(!reader_writer_start(READER_WRITE_COUNT,write_card,finish_card));
    assert(!reader_writer_start(READER_WRITE_CARD,NULL,finish_card));
    assert(!reader_writer_start(READER_WRITE_CARD,write_card,NULL));
    fail_create = true;
    assert(!reader_writer_start(READER_WRITE_CARD,write_card,finish_card));
    fail_create = false;
    now_us = 999999;
    assert(!reader_writer_start(READER_WRITE_CARD,write_card,finish_card) && attempts==1);
    ++now_us;
    assert(reader_writer_start(READER_WRITE_CARD,write_card,finish_card));
    assert(xSemaphoreTake(&lanes[READER_WRITE_CARD].entered,portMAX_DELAY));
    assert(reader_writer_card_busy() && reader_writer_card_running());
    assert(reader_progress_reserve(book));
    reader_progress_mark_latest(book);
    book_progress_t value={.file_size=6000,.byte_off=100,.px=24};
    assert(reader_progress_write(book,&value,true));
    for (unsigned cycle=0;cycle<32;++cycle) {
        unsigned expected=value.byte_off;
        assert(reader_progress_submit(book,checkpoint_done));
        assert(xSemaphoreTake(&lanes[READER_WRITE_FLASH].entered,portMAX_DELAY));
        unsigned baseline = waits;
        for (unsigned turn=0;turn<24;++turn) {
            ++value.byte_off;
            assert(reader_progress_write(book,&value,true));
            assert(!reader_writer_collect(READER_WRITE_CARD,false));
            assert(!reader_writer_collect(READER_WRITE_FLASH,false));
            assert(!reader_writer_start(READER_WRITE_CARD,write_card,finish_card));
            assert(!reader_progress_submit(book,checkpoint_done));
        }
        assert(waits==baseline);
        unsigned before = pauses;
        reader_writer_turn(true);
        reader_writer_yield(READER_WRITE_CARD);
        reader_writer_yield(READER_WRITE_FLASH);
        if (cycle % 2) reader_writer_turn(false);
        xSemaphoreGive(&lanes[READER_WRITE_FLASH].resume);
        assert(!pthread_join(lanes[READER_WRITE_FLASH].thread,NULL));
        assert(cycle % 2 ? pauses==before : pauses>before);
        assert(reader_writer_collect(READER_WRITE_FLASH,false));
        assert(reader_writer_collect(READER_WRITE_FLASH,false));
        book_progress_t restored;
        assert(reader_progress_restore(book,6000,&restored)&&restored.byte_off==value.byte_off);
        assert(saved==expected&&completed==cycle+1&&!card_done);
    }
    reader_writer_turn(true);
    assert(!reader_writer_card_pause_requested());
    xSemaphoreGive(&lanes[READER_WRITE_CARD].resume);
    assert(!pthread_join(lanes[READER_WRITE_CARD].thread,NULL));
    assert(reader_writer_collect(READER_WRITE_CARD,true));
    assert(card_done==1&&reader_writer_collect(READER_WRITE_CARD,true)&&card_done==1);
    assert(!reader_writer_card_busy() && !reader_writer_card_running());
    reader_writer_turn(true);assert(reader_writer_card_busy());
    reader_writer_turn(false);assert(!reader_writer_card_busy());
    reader_progress_discard(book);
    puts("PASS: blocked TF writer, 32 concurrent flash saves, 768 newer positions, bounded yield and immediate frame release, one UI completion per job");
}
'''

with tempfile.TemporaryDirectory(prefix="reader-writer-") as directory:
    tmp = Path(directory)
    env, compiler = toolchain(tmp)
    (tmp / "freertos").mkdir()
    for name in ("esp_timer.h", "freertos/FreeRTOS.h", "freertos/task.h", "freertos/semphr.h"):
        (tmp / name).write_text("#pragma once\n")
    (tmp / "esp_err.h").write_text("#pragma once\ntypedef int esp_err_t;\n#define ESP_OK 0\n")
    (tmp / "esp_heap_caps.h").write_text("#pragma once\n#define MALLOC_CAP_SPIRAM 1\n#define MALLOC_CAP_8BIT 2\n"
                                         "#define heap_caps_malloc(n, caps) malloc(n)\n")
    src, exe = tmp / "writer.c", tmp / "writer"
    src.write_text(UNIT)
    subprocess.run(compiler + ["-std=gnu11", "-Wall", "-Wextra", "-Werror", "-pthread",
                              "-fsanitize=address,undefined", "-I" + str(tmp), "-I" + str(ROOT / "main/book"),
                              "-I" + str(ROOT / "main/services"), str(src), "-o", str(exe)], check=True, env=env)
    subprocess.run([str(exe)], check=True, env=env, timeout=15)
