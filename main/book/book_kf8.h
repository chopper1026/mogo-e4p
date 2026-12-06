/* SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: GPL-3.0-only
 * 中文：无 DRM KF8（AZW3）书源；双格式文件固定使用 KF8 分支，不改原书。
 * English: DRM-free KF8 (AZW3) source; hybrids always select the KF8 rendition, never modifying originals.
 * 冻结：v1 进度以组装章节 HTML 字节坐标为基础；改变分支选择、切分或规范化坐标前必须迁移进度与书签。
 * Frozen: v1 progress uses assembled chapter HTML byte coordinates; migrate progress/bookmarks before changing selection, splitting or normalization.
 */
#pragma once
#include "html_text.h"

typedef struct book_kf8 book_kf8_t;

esp_err_t book_kf8_open(const char *path, book_kf8_t **out);
void book_kf8_close(book_kf8_t *book);
size_t book_kf8_chapter_count(const book_kf8_t *book);
size_t book_kf8_navigation_count(const book_kf8_t *book);
size_t book_kf8_navigation_chapter(const book_kf8_t *book, size_t position);
size_t book_kf8_navigation_source_offset(const book_kf8_t *book, size_t position);
esp_err_t book_kf8_navigation_title(const book_kf8_t *book, size_t position, char *buf, size_t cap);
esp_err_t book_kf8_chapter_title(const book_kf8_t *book, size_t index, char *buf, size_t cap);
esp_err_t book_kf8_chapter_name(const book_kf8_t *book, size_t index, char *buf, size_t cap);
esp_err_t book_kf8_load_target(book_kf8_t *book, size_t index, const char *anchor,
                               size_t source_offset, size_t *text_offset, html_text_t *out);
/// 按需解析跨章 KF8 脚注（kf8-pos:fid:off 或相对 HTML 锚点），提取单段纯文本到 out，不切换章节。
/// Resolve a cross-chapter KF8 footnote (kf8-pos:fid:off or relative HTML anchor) into out without switching chapters.
esp_err_t book_kf8_resolve_note(book_kf8_t *book, size_t current_chapter,
                                const char *href, size_t href_len, char *out, size_t cap);
uint32_t book_kf8_total_bytes(const book_kf8_t *book);
uint32_t book_kf8_chapter_byte_offset(const book_kf8_t *book, size_t index);
esp_err_t book_kf8_image(book_kf8_t *book, size_t chapter, const char *src,
                         uint8_t **data, size_t *size, bool *png);
esp_err_t book_kf8_image_dimensions(book_kf8_t *book, size_t chapter, const char *src,
                                    unsigned *width, unsigned *height);
esp_err_t book_kf8_cover_bounded(const char *path, uint8_t **data, size_t *size,
                                 bool *png, size_t budget);
esp_err_t book_kf8_metadata(const char *path, char *title, size_t title_cap,
                            char *author, size_t author_cap);
esp_err_t book_kf8_metadata_cached(const char *path, char *title, size_t title_cap,
                                   char *author, size_t author_cap);
