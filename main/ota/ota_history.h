/*
 * SPDX-FileCopyrightText: 2026 mogo
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * 中文：最近一次 OTA 升级记录的 TF 卡两阶段原子持久化，不占用 NVS。
 * English: Two-stage atomic TF-card persistence for the latest OTA upgrade record, using zero NVS.
 *
 * 冻结：升级重启前仅写入暂存文件；仅当重启进入匹配的新版本后才转正覆盖正式记录，回滚或失败不覆盖旧历史。
 * Frozen: Only write the staged file before rebooting; promote into the active record only after booting
 * into the matching target version so rollbacks or aborted updates never overwrite previous history.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "ota_online.h"

#ifdef __cplusplus
extern "C" {
#endif

/// 最近一次已完成 OTA 升级的只读记录。/ Read-only record of the latest completed OTA upgrade.
typedef struct {
    bool valid;              ///< 是否存在有效的历史记录 / Whether a valid history record exists
    bool signed_verified;    ///< 官方签名校验是否通过 / Whether official signature verification passed
    char version[33];        ///< 升级目标版本 / Target version string
    char date[16];           ///< 升级日期 YYYY-MM-DD（可为空）/ Upgrade date YYYY-MM-DD (may be empty)
    char notes[384];         ///< 本次升级更新说明 / Release notes for the upgrade
} ota_history_t;

/// 将 __DATE__ / esp_app_desc_t.date（如 "Dec 26 2026"）转为 "YYYY-MM-DD"。
/// Convert __DATE__ / esp_app_desc_t.date (e.g. "Dec 26 2026") to "YYYY-MM-DD".
bool ota_history_format_build_date(const char *app_date, char *out, size_t cap);

/// 在提交新启动槽并重启前将本次升级说明暂存到 TF 卡；无卡或写失败不阻塞升级。
/// Stage target release notes on the TF card before committing boot; absence or write failure never blocks OTA.
bool ota_history_stage(const pico_release_t *release, const char *date_ymd, bool signed_verified);

/// 清理未转正的暂存记录（例如提交启动槽失败时）。
/// Remove any unpromoted staged record (e.g. if committing the boot slot failed).
void ota_history_clear_staged(void);

/// 在 TF 卡已挂载时检查并转正匹配的暂存记录，并读取当前生效的最近一次升级记录。
/// 禁止在 render() 中调用。
/// Promote a matching staged record when the TF card is mounted and load the active latest history.
/// Never call from render().
bool ota_history_load(const char *running_version, const char *build_date_ymd, ota_history_t *out);

#ifdef __cplusplus
}
#endif
