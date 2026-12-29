// 手动控制开始和完成顺序，不依赖宿主调度时机。/ Control work and completion deterministically without relying on host scheduling.
#pragma once
#include <stddef.h>
#include "../main/services/reader_writer.h"

static bool hold_writes, reject_writes;
static unsigned write_joins;
static struct writer_fixture {
    void (*run)(void);
    void (*finish)(void);
} fake_writes[READER_WRITE_COUNT];

bool reader_writer_start(reader_write_target_t target, void (*run)(void), void (*finish)(void)) {
    struct writer_fixture *job = &fake_writes[target];
    if (reject_writes || job->finish) return false;
    job->run = run;
    job->finish = finish;
    return true;
}

bool reader_writer_collect(reader_write_target_t target, bool wait) {
    struct writer_fixture *job = &fake_writes[target];
    if (!job->finish) return true;
    if (hold_writes && !wait) return false;
    if (wait) ++write_joins;
    job->run();
    void (*finish)(void) = job->finish;
    job->finish = NULL;
    finish();
    return true;
}

bool reader_writer_card_running(void) { return hold_writes && fake_writes[READER_WRITE_CARD].finish != NULL; }
void reader_writer_turn(bool active) { (void)active; }
void reader_writer_yield(reader_write_target_t target) { (void)target; }
