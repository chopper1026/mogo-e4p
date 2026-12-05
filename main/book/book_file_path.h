/* SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 中文：本地阅读器支持的文件格式；持久历史不是支持书源的依据。
 * English: Local reader file formats; persistent history never implies source support.
 */
#pragma once
#include <stdbool.h>
#include <string.h>
#include <strings.h>

/// 仅检查完整文件名的TXT/EPUB/MOBI/AZW3扩展名，真实格式由后端校验。
/// Check TXT/EPUB/MOBI/AZW3 extensions only; each backend validates the actual format.
static inline bool book_file_path_supported(const char *path) {
    if (!path || !*path) return false;
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    const char *ext = strrchr(name, '.');
    return ext && (!strcasecmp(ext, ".txt") || !strcasecmp(ext, ".epub") ||
                   !strcasecmp(ext, ".mobi") || !strcasecmp(ext, ".azw3"));
}

/// 是否为 TF 卡划线笔记导出目录下的文件（只供查阅，不计入最近阅读与续读记录）。
/// Whether path lives under the TF card highlights export folder (view-only, excluded from recent reading).
static inline bool book_file_path_is_highlight_export(const char *path) {
    return path && !strncasecmp(path, "/sdcard/highlights/", 19);
}
