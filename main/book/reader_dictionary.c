/* SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: GPL-3.0-only
 * 中文：工作任务不接触字体、画面或阅读位置，主任务接收有界结果。
 * English: The worker never touches fonts, frames or reader position; the UI receives bounded results. */
#include "reader_dictionary.h"
#include "reader_selection.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

typedef struct {
    atomic_bool cancelled;
    SemaphoreHandle_t done;
    book_dictionary_kind_t kind;
    char query[BOOK_DICTIONARY_QUERY_MAX + 1];
    book_dictionary_result_t result;
} dictionary_job_t;
static dictionary_job_t *s_job;
static bool cancelled(void *context) { return atomic_load(&((dictionary_job_t *)context)->cancelled); }
static void query_task(void *context) {
    dictionary_job_t *job = context;
    char path[192];
    char key[BOOK_DICTIONARY_QUERY_MAX + 1];
    if (job->kind != BOOK_DICTIONARY_CHINESE && !reader_selection_english_key(job->query, key))
        job->result.status = BOOK_DICTIONARY_NOT_FOUND;
    else if (book_dictionary_path("/sdcard/dictionaries", job->kind, path, sizeof(path)))
        book_dictionary_lookup(path, job->kind == BOOK_DICTIONARY_CHINESE ? job->query : key,
                               &job->result, cancelled, job);
    else job->result.status = BOOK_DICTIONARY_IO;
    job->result.kind = job->kind;
    memcpy(job->result.query, job->query, strlen(job->query) + 1);
    xSemaphoreGive(job->done);
    vTaskDelete(NULL);
}
void reader_dictionary_cancel(void) {
    dictionary_job_t *job = s_job;
    if (!job) return;
    atomic_store(&job->cancelled, true);
    xSemaphoreTake(job->done, portMAX_DELAY);
    vSemaphoreDelete(job->done); free(job); s_job = NULL;
}
bool reader_dictionary_start(book_dictionary_kind_t kind, const char *query) {
    reader_dictionary_cancel();
    if (!query || !*query || strnlen(query, 129) > 128) return false;
    dictionary_job_t *job = calloc(1, sizeof(*job));
    if (!job) return false;
    atomic_init(&job->cancelled, false);
    job->done = xSemaphoreCreateBinary();
    if (!job->done) { free(job); return false; }
    job->kind = kind;
    memcpy(job->query, query, strlen(query) + 1);
    if (xTaskCreate(query_task, "dictionary", 6144, job, 3, NULL) != pdPASS) {
        vSemaphoreDelete(job->done); free(job); return false;
    }
    s_job = job; return true;
}
bool reader_dictionary_poll(book_dictionary_result_t *result) {
    dictionary_job_t *job = s_job;
    if (!job || !result || xSemaphoreTake(job->done, 0) != pdTRUE) return false;
    *result = job->result;
    vSemaphoreDelete(job->done); free(job); s_job = NULL; return true;
}
