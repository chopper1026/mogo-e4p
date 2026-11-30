#pragma once
#include "read_sync_secure.h"
#define RS_PROGRESS_VERSION UINT32_C(0x52530103)
typedef struct {
    bool incompatible;
    unsigned updated, skipped, completed, total;
} rs_counts_t;
/// 两端同意后按相同内容顺序交换并提交。/ After consent, exchange and commit in matching content order.
bool rs_exchange(rs_link_t* l, bool host, bool (*cancel)(void), void (*report)(rs_counts_t));
/// 本地交换成功后确认整场完成；加入方先发，证明已收到最后一本的回执。
/// After a successful exchange, the joiner confirms session completion first, proving it got the final book ack.
bool rs_exchange_finish(rs_link_t* link, bool host);
