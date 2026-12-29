// 阅读周期写入由主任务投递和收回，每种介质同时最多一份快照。
// The UI submits and reaps periodic reader writes, with one outstanding snapshot per medium.
#pragma once
#include <stdbool.h>

typedef enum {
    READER_WRITE_FLASH, ///< 机内书位与票根 / Internal checkpoints and ticket totals
    READER_WRITE_CARD,  ///< TF 手账与书摘 / Card journal and excerpts
    READER_WRITE_COUNT, ///< 独立写入通道数 / Number of independent writers
} reader_write_target_t;

/// 主任务独占调度。run 仅使用独立快照，finish 在主任务恰好调用一次。忙或资源不足时不接管。
/// UI scheduling only. Run on an isolated snapshot and finish once on the UI. Decline when busy or short of memory.
bool reader_writer_start(reader_write_target_t target, void (*run)(void), void (*finish)(void));
/// 收回已完成的工作，返回通道是否空闲。仅同步保存和资源交接时允许等待。
/// Reap completed work and report idleness. Only synchronous saves and handoffs may wait.
bool reader_writer_collect(reader_write_target_t target, bool wait);

/// 翻页开始时暂缓已投递的下一段写入，推屏返回后撤销；失败路径有超时保护。
/// Defer the next block of an outstanding write during a turn, clearing after presentation or a bounded fallback.
void reader_writer_turn(bool active);
/// 仅让当前通道的工作者在不持有介质锁和供电锁时短暂让路。/ Pause only this lane's worker, outside volume and power locks.
void reader_writer_yield(reader_write_target_t target);

/// 仅 TF 工作者检测翻页请求，允许在持卷锁时查询，不等待。/ Only the card worker reports a turn request. Safe to query under a volume lock.
bool reader_writer_card_pause_requested(void);
/// 阅读写卡任务正在运行且尚未停在让路点，预绘可暂缓借用字体。/ Defer speculative font use while a card writer is running outside a yield point.
bool reader_writer_card_running(void);
/// 普通日志批次启动前查询，避开翻页和阅读写卡。/ Defer ordinary log batch starts during a turn or a reader card operation.
bool reader_writer_card_busy(void);
