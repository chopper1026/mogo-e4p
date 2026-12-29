/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 小纸 Pico SDMMC 探测、挂载、格式化。
 *
 * Read Pico SDMMC probe, mount, and format.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool present;
    bool mounted;
    bool needs_format;
    char name[8];
    char identity[40]; ///< 只读CID身份，供书库隔离；未挂载时为空。/ Read-only CID identity for library isolation; empty when unmounted.
    uint64_t capacity_bytes;
    // capacity 是物理卡大小；已用/可用只按挂载的文件系统统计。
    // Physical card size is separate from the mounted filesystem's usable capacity.
    uint64_t filesystem_bytes;
    uint64_t free_bytes;
    bool space_valid; ///< 挂载后按需统计，未知时不能按满卡处理。/ Count on demand after mount. Unknown does not mean full.
    esp_err_t space_error;
    esp_err_t error;
    uint32_t freq_khz;       ///< 成功挂载时协商的 SDMMC 时钟（kHz），未挂载为 0 / Negotiated SDMMC clock in kHz when mounted
    uint8_t probe_attempts;  ///< 本次挂载尝试次数 / Mount probe attempts used
} board_sd_info_t;

/// 存储可用性观察者回调（供系统日志服务在卸卡/格式化/USB 读卡前同步停写与落盘）。
/// Storage availability callback so the system log service flushes and pauses before unmount/format/USB.
typedef bool (*board_sd_storage_cb_t)(bool available, uint32_t timeout_ms);
/// 注册系统日志存储状态回调；注册时若卡已挂载不会主动回调，调用方可查询 board_sd_is_mounted()。
/// Register the system log storage callback; callers may query board_sd_is_mounted() for initial state.
void board_sd_set_sys_log_storage_cb(board_sd_storage_cb_t cb);

/// 首次无卡开机后插卡可重新探测；已挂载卡拔出失效仍须显式 remount。
/// / Probe a first insertion after an empty boot; a removed mounted card still needs explicit remount.
esp_err_t board_sd_start_probe(void);
/// 查询有效 CD 并锁存拔卡失效；检测通信失败保留快照。重新插入须显式 remount。
/// / Latch removal only from valid CD; detection I/O failure preserves snapshots. Reinsertion needs explicit remount.
esp_err_t board_sd_get_info(board_sd_info_t* info);
/// 检查当前本机挂载；后台巡检忙时仍认可有效快照，不等待也不发起挂载。
/// / Check the current local mount; busy health checks preserve valid snapshots. Does not wait or mount.
bool board_sd_is_mounted(void);
/// 更新空间快照，不重挂载、不写卡；勿在 render 中调用。
/// Refresh allocation statistics without remounting or writing; never call from render.
esp_err_t board_sd_refresh_space(void);
/// 按需刷新并返回可用字节数，失败返回零。/ Refresh on demand and return available bytes, or zero on failure.
uint64_t board_sd_free_bytes(void);
/// 只验证写入余量，允许提前结束，不发布部分计数。/ Check write headroom without publishing partial counts.
bool board_sd_has_space(uint64_t required);
/// FAT32 每批前检查无阻塞回调。要求暂停时先释放卷锁，恢复后从头核算；回调不可访问文件。
/// Check a nonblocking callback between FAT32 batches. Unlock before pausing and recount on resume. No file access in the callback.
bool board_sd_has_space_pausable(uint64_t required, bool (*pause_requested)(void));
/// 使用 FatFs 长文件名大小写规则比较同一路径；不访问卡、不解析短名或点路径。
/// Compare paths with FatFs long-name case folding; no I/O, short aliases, or dot-path resolution.
bool board_sd_path_equal(const char *path, const char *other);
/// 返回 path 中同路径后的空串或下级的 / 后缀；不匹配返回 NULL，字符宽度可不同。
/// Return a borrowed empty or slash-led suffix in path, or NULL on mismatch, even with differing UTF-8 widths.
const char *board_sd_path_suffix(const char *path, const char *base);
/// 读取已挂载 TF 的隐藏/系统属性；不挂载也不写入。/ Read FAT hidden/system attributes without mounting or writing.
esp_err_t board_sd_path_hidden(const char *path, bool *hidden);
typedef struct board_sd_dir board_sd_dir_t;
typedef struct {
    const char *name; ///< 借用至下次读取或关闭；NULL 表示结束。/ Borrowed until the next read or close; NULL at EOF.
    uint64_t size; ///< 文件字节数。/ File size in bytes.
    int64_t modified; ///< 与 VFS stat 相同的修改时间（秒）。/ Modification time in seconds, matching VFS stat.
    bool directory; ///< FAT 目录条目。/ FAT directory entry.
    bool hidden; ///< 设置了 FAT 隐藏或系统属性。/ FAT hidden or system attribute is set.
} board_sd_dir_entry_t;

/// 只读遍历已挂载的 TF 目录；不发起挂载。调用方必须在卸载或交给 USB 前关闭。
/// Iterate a mounted TF directory read-only without mounting. Callers must close before unmount or USB handoff.
esp_err_t board_sd_dir_open(const char *path, board_sd_dir_t **out);
/// 单次读取同时返回文件属性；ESP_OK 且 name 为 NULL 表示结束。
/// Read one entry with its attributes; ESP_OK with NULL name indicates EOF.
esp_err_t board_sd_dir_read(board_sd_dir_t *dir, board_sd_dir_entry_t *out);
/// 关闭目录并释放游标。/ Close the directory and release its cursor.
void board_sd_dir_close(board_sd_dir_t *dir);
/// 调用前关闭所有字体、阅读及上传句柄；这是拔卡失效后恢复挂载的唯一入口。
/// / Close all font, reader and upload handles first; this is the only recovery entry after removal invalidation.
esp_err_t board_sd_remount(void);
/// 仅显式用户确认后调用；失效挂载必须先 remount，绝不自动建议格式化拔出的卡。
/// / Explicit user confirmation only; an invalidated mount needs remount first, never a removal-triggered format suggestion.
esp_err_t board_sd_format(void);
/// 已挂载则卸载落盘。探测未完成返回 ESP_ERR_NOT_FINISHED。
/// / Unmount if mounted so writes land. ESP_ERR_NOT_FINISHED while probing.
esp_err_t board_sd_sync(void);

#ifdef __cplusplus
}
#endif
