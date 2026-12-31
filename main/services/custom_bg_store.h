#pragma once

#include "theme_bg_model.h"

/// 本地相册只保存设备生成的标识和展示名称。/ Albums store device-issued IDs and display names only.
typedef struct {
    char id[17];                      ///< 随机十六进制标识 / Random hex ID
    char name[THEME_BG_NAME_MAX];     ///< 展示名 / Display name
} custom_bg_entry_t;

typedef struct {
    uint32_t magic;                   ///< 文件格式与位置 / Format and slot
    uint32_t count;                   ///< 图数 / Item count
    custom_bg_entry_t entries[THEME_BG_MAX_ITEMS]; ///< 上传顺序 / Upload order
    uint32_t checksum;                ///< 索引校验 / Index CRC
} custom_bg_album_t;

/// 校验 UTF-8 展示名。/ Validate UTF-8 display names.
bool custom_bg_name_valid(const char *name);
/// 读取已提交索引，必要时从备份恢复。/ Read committed index with backup recovery.
bool custom_bg_load(bool nav, custom_bg_album_t *album);
/// 只解析索引内的文件。/ Resolve indexed files only.
bool custom_bg_path(bool nav, const custom_bg_album_t *album, const char *id, char *out, size_t cap);
/// 原子发布已校验的 PNG 和索引。/ Publish a validated PNG and its index.
bool custom_bg_add(bool nav, custom_bg_album_t *album, const char *id, const char *name,
                   const uint8_t *png, size_t size);
/// 先提交索引，再回收文件。/ Commit index before reclaiming a file.
bool custom_bg_remove(bool nav, custom_bg_album_t *album, const char *id);
/// 校验位置、灰度格式和完整块。/ Validate slot, grayscale format and complete chunks.
bool custom_bg_png_valid(bool nav, const uint8_t *p, size_t len);
