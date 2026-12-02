/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 书源根目录、挂载与容量策略，不包含界面。
 * Book roots, mounting and capacity policy without UI.
 *
 * 冻结：SD 优先；内置存储单文件最多 1 MiB，仅首次使用挂载。
 * Frozen: prefer SD; flash files are limited to 1 MiB and mounted lazily.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "book_path.h"

#define BOOK_STORE_FLASH_FILE_MAX (1024U * 1024U)
#define BOOK_STORE_ROOT_MAX 3

typedef struct {
    /// 书目录绝对路径。/ Absolute book directory path.
    char path[128];
    /// 内置存储标记。/ Internal-storage marker.
    bool is_flash;
} book_store_root_t;

/// 返回可用目录，SD 在前；至少一个可用即成功。仅在确认逻辑卷全空时允许首次格式化。
/// Return usable roots, SD first; succeeds if any is usable. May initialize only a verified blank internal volume.
esp_err_t book_store_roots(book_store_root_t out[BOOK_STORE_ROOT_MAX], int* n);
/// 同步只枚举已有目录：不建目录、不初始化空卷，不修改书架扫描状态。/ Sync lists existing roots without creating directories, initializing volumes or changing shelf scan state.
esp_err_t book_store_existing_roots(book_store_root_t out[BOOK_STORE_ROOT_MAX], int* n);
/// 最近一次 roots 扫描有来源失败；未插 SD 不算失败，成功返回也可能为 true。
/// Whether the last roots scan lost a source; absent SD is not failure, and a successful call may still be degraded.
bool book_store_roots_degraded(void);
/// 选择上传目录；SD 已挂载时不回退掩盖其目录错误。/ Select upload root; do not hide a mounted SD directory error.
esp_err_t book_store_upload_root(book_store_root_t* out);
/// 单文件限制；SD 为 SIZE_MAX。/ File limit; SIZE_MAX for SD.
size_t book_store_file_limit(const book_store_root_t* root);
/// 查询实时剩余容量，错误返回 0。/ Query current free capacity, returning zero on error.
uint64_t book_store_free_bytes(const book_store_root_t* root);
/// 仅查询内置分区是否已挂载，不触发挂载。/ Inspect flash mount state without mounting.
bool book_store_flash_ready(void);
/// 为本机数据挂载已有内置卷，绝不格式化或访问TF卡。/ Mount an existing internal volume for local data; never format or access SD.
esp_err_t book_store_prepare_data(void);
/// 仅书库、手账、配置导出及已确认且校验通过的恢复使用；仅初始化确认全空的机内逻辑卷，不访问 TF 卡。
/// Library, journal, export and confirmed validated restore only. May initialize a verified erased internal volume; never accesses SD.
esp_err_t book_store_prepare_or_init_blank(void);
/// 手动检查/重建结果；可挂载的卷不会被重建。/ Manual check/rebuild results; mountable volumes are never rebuilt.
typedef enum {
    BOOK_RECOVERY_READY,       ///< 可用，不需重建 / Already mountable
    BOOK_RECOVERY_UNMOUNTABLE, ///< 非空且完整可读，但无法挂载 / Nonblank and readable, but cannot mount
    BOOK_RECOVERY_VERIFIED,    ///< 已重新挂载并验证读写 / Remounted and read/write verified
    BOOK_RECOVERY_BUSY,        ///< 写入保护未就绪 / Flash guard unavailable
    BOOK_RECOVERY_LAYOUT,      ///< 分区布局不符 / Unexpected partition layout
    BOOK_RECOVERY_IO,          ///< 检查或重建失败 / Inspection or rebuild failed
    BOOK_RECOVERY_VERIFY,      ///< 重新挂载或读写校验失败 / Remount or file verification failed
    BOOK_RECOVERY_BLANK,       ///< 检查确认全空，不需提示重建 / Verified blank; no rebuild prompt
} book_recovery_result_t;
typedef enum {
    BOOK_RECOVERY_CHECK,     ///< 挂载或检查卷，不建卷 / Mount or inspect, never format
    BOOK_RECOVERY_RECHECK,   ///< 复检，只可初始化全空卷 / Retry; initialize only verified blank media
    BOOK_RECOVERY_REBUILD,   ///< 已在独立确认页确认，文件任务已交还 / Confirmed on a separate screen, workers quiesced
} book_recovery_action_t;
/// 维护页专用；先验证产品布局，不能替代普通数据访问。/ Maintenance page only; verify product layout before I/O.
book_recovery_result_t book_store_recover(book_recovery_action_t action);
/// 仅删除已挂载书根内（含子目录）的普通 TXT/EPUB/MOBI/AZW3 文件，拒绝越界，再清对应进度及 last。
/// Delete only a regular TXT/EPUB/MOBI/AZW3 file below a mounted book root, reject escapes, then forget progress and last path.
/// 先清同名普通覆盖备份；仅有备份时先恢复再删除，失败不声称文件已删。
/// Clear matching regular replacement backups first; restore backup-only files before deletion and report failures as not removed.
/// removed 为文件已删或已不存在；此时进度清理仍可能失败，可单独重试。调用方负责关闭句柄及通知版本。
/// removed means deleted or already absent; failed progress cleanup can be retried separately. Caller closes handles and notifies revision.
esp_err_t book_store_delete(const char* path, bool* removed);
/// 上传结束后由UI线程通知书架重扫；不修改已保存的阅读进度。
/// Notify a shelf rescan from the UI thread after upload without changing saved progress.
void book_store_notify_changed(void);
/// 当前内容版本，仅由UI线程读写。/ Content revision, accessed only by the UI thread.
unsigned book_store_revision(void);
