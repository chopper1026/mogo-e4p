// 阅读页独占的相邻章试排任务。/ Speculative neighbor task owned exclusively by the reader UI.
#pragma once
#include <stdbool.h>
#include "esp_err.h"

/// 候选只持有私有状态。checkpoint 返回真时须立即放弃，不得发布部分结果。
/// Keep private state only. Unwind on a true checkpoint result and never publish partial work.
typedef bool (*reader_neighbor_job_t)(bool (*checkpoint)(void *),void *ctx);

/// UI 在空闲时授予一次独占的书源和字体借用，交还后才返回。未完成时仅可续做同一任务或取消。
/// Grant exclusive source and font use for an idle step, returning after handoff. Resume the same job or cancel it.
esp_err_t reader_neighbor_step(reader_neighbor_job_t build);
/// 仅 UI 查询，判断挂起的是不是指定工作。/ UI-only query for the owner of parked work.
bool reader_neighbor_parked(reader_neighbor_job_t build);
/// 仅在交还后调用。释放候选引用的书源或版面前，先唤醒并回收挂起的任务。
/// Only after handoff. Wake and reap suspended work before releasing the borrowed source or layout.
void reader_neighbor_cancel(void);
