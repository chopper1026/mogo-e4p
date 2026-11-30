#pragma once
#include "read_sync_secure.h"
#define RS_PROGRESS_VERSION UINT32_C(0x52530103)
#define RS_BOOK_NAME_CAP 96
typedef enum {
    RS_STAGE_NONE = 0,  ///< 准备中 / Preparing
    RS_STAGE_SCAN,      ///< 扫描本机书籍 / Scanning local books
    RS_STAGE_HASH,      ///< 校验候选书籍指纹 / Hashing candidate books
    RS_STAGE_MATCH,     ///< 等待对端并匹配共有书籍 / Waiting for peer and matching shared books
    RS_STAGE_SYNC,      ///< 同步共有书籍进度 / Syncing shared book progress
    RS_STAGE_FINISH,    ///< 确认收尾 / Finalizing session
} rs_stage_t;
typedef struct {
    bool incompatible;
    unsigned updated, skipped, completed, total;
} rs_counts_t;
typedef struct {
    rs_stage_t stage;
    unsigned scanned;                    ///< 已扫描本机书数 / Local books scanned so far
    unsigned hash_done, hash_total;      ///< 候选校验完成/总数 / Candidate books hashed / total
    unsigned sync_done, sync_total;      ///< 共有书同步完成/总数 / Shared books synced / total
    unsigned updated;                    ///< 本机已更新进度数 / Local progress records updated
    char current_book[RS_BOOK_NAME_CAP]; ///< 当前处理书名（去扩展名）/ Current display book name (stem)
} rs_progress_t;
typedef struct {
    void (*counts)(rs_counts_t);
    void (*progress)(const rs_progress_t*);
    void (*pause_point)(void);
} rs_exchange_hooks_t;
/// 两端同意后按相同内容顺序交换并提交。/ After consent, exchange and commit in matching content order.
bool rs_exchange(rs_link_t* l, bool host, bool (*cancel)(void), const rs_exchange_hooks_t* hooks);
/// 本地交换成功后确认整场完成；加入方先发，证明已收到最后一本的回执。
/// After a successful exchange, the joiner confirms session completion first, proving it got the final book ack.
bool rs_exchange_finish(rs_link_t* link, bool host);
