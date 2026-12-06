/* SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 中文：TXT、EPUB、MOBI 与 AZW3 单实例书源分派，不依赖界面。
 * English: Singleton TXT, EPUB, MOBI and AZW3 source dispatch without UI dependencies.
 * 冻结：TXT 保留源字节；EPUB 采用累计 spine HTML 字节；MOBI6 固定 v1 原始 HTML 分段；AZW3 采用 v1 组装章节 HTML 字节；不改原书。
 * Frozen: TXT keeps source bytes; EPUB uses cumulative spine HTML; MOBI6 fixes v1 raw HTML segments; AZW3 uses v1 assembled chapter HTML bytes; never modify originals.
 * 中文：按用户要求新增原生 AZW3（KF8）书源，不改变 TXT/EPUB/MOBI6 的既有进度语义。
 * English: User-requested native AZW3 (KF8) support preserves existing TXT/EPUB/MOBI6 progress semantics.
 */
#include "../diagnostics/reader_perf.h"
#include "../diagnostics/reader_memory.h"
#include "book_source_internal.h"
#include "book_epub.h"
#include "book_mobi.h"
#include "book_kf8.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
static book_txt_t s_book;
static book_epub_t *s_epub;
static book_mobi_t *s_mobi;
static book_kf8_t *s_azw3;
size_t book_open_min_psram_block(const char *path) {
    const char *ext = path ? strrchr(path, '.') : NULL;
    return ext && !strcasecmp(ext, ".txt") ? sizeof(book_entry_t) * BOOK_CHAPTER_MAX : 0;
}

esp_err_t book_open(const char *path) {
    book_close();
    if (!path || !*path) return ESP_ERR_INVALID_ARG;
    const char *ext = strrchr(path, '.');
    if (ext && !strcasecmp(ext, ".epub")) return book_epub_open(path, &s_epub);
    if (ext && !strcasecmp(ext, ".mobi")) return book_mobi_open(path, &s_mobi);
    if (ext && !strcasecmp(ext, ".azw3")) return book_kf8_open(path, &s_azw3);
    if (!ext || strcasecmp(ext, ".txt")) return ESP_ERR_NOT_SUPPORTED;
    esp_err_t err = book_txt_open(&s_book, path);
    if (err != ESP_OK) book_close();
    return err;
}
void book_close(void) {
    book_epub_close(s_epub); s_epub = NULL;
    book_mobi_close(s_mobi); s_mobi = NULL;
    book_kf8_close(s_azw3); s_azw3 = NULL;
    if (s_book.file) fclose(s_book.file);
    free(s_book.entries); free(s_book.nav); memset(&s_book, 0, sizeof(s_book));
}

// 浅睡切 P05 前关闭所有书源的文件句柄；不释放书源，唤醒后按各自路径重开。
// Close every book source's file handle before P05 is cut in light sleep; the source is kept,
// and on wake each is reopened by its own path.
void book_suspend_io(void) {
    if (s_book.file) { fclose(s_book.file); s_book.file = NULL; }
    if (s_mobi) book_mobi_suspend_io(s_mobi);
    if (s_epub) book_epub_suspend_io(s_epub);
}

// 唤醒重挂后按各自路径重开书源文件句柄；开失败保持关闭，下次读取自然失败，不崩溃。
// Reopen each book source's file handle by path after the remount; a failed open stays closed
// so the next read fails gracefully.
void book_resume_io(void) {
    if (!s_book.file && s_book.path[0]) s_book.file = fopen(s_book.path, "rb");
    if (s_mobi) book_mobi_resume_io(s_mobi);
    if (s_epub) book_epub_resume_io(s_epub);
}
void book_set_embedded_fonts(bool on) {
    if (s_epub) book_epub_set_fonts_enabled(s_epub, on);
}
size_t book_chapter_count(void) {
    return s_azw3 ? book_kf8_chapter_count(s_azw3) : s_mobi ? book_mobi_chapter_count(s_mobi) :
        s_epub ? book_epub_chapter_count(s_epub) : s_book.count;
}
size_t book_navigation_count(void) {
    return s_azw3 ? book_kf8_navigation_count(s_azw3) : s_mobi ? book_mobi_navigation_count(s_mobi) :
        s_epub ? book_epub_navigation_count(s_epub) : s_book.nav_count ? s_book.nav_count : s_book.count;
}
size_t book_navigation_chapter(size_t position) {
    if (s_azw3) return book_kf8_navigation_chapter(s_azw3, position);
    if (s_mobi) return book_mobi_navigation_chapter(s_mobi, position);
    if (s_epub) return book_epub_navigation_chapter(s_epub, position);
    if (s_book.nav_count) return position < s_book.nav_count ? s_book.nav[position].part : SIZE_MAX;
    return position < s_book.count ? position : SIZE_MAX;
}
esp_err_t book_navigation_title(size_t position, char *buf, size_t cap) {
    if (s_azw3) return book_kf8_navigation_title(s_azw3, position, buf, cap);
    if (s_mobi) return book_mobi_navigation_title(s_mobi, position, buf, cap);
    if (s_epub) return book_epub_navigation_title(s_epub, position, buf, cap);
    if (!s_book.nav_count) return book_chapter_title(position, buf, cap);
    if (!buf || !cap || position >= s_book.nav_count) return ESP_ERR_INVALID_ARG;
    const char *title = s_book.nav[position].title;
    size_t n = strlen(title);
    if (n >= cap) { buf[0] = 0; return ESP_ERR_INVALID_SIZE; }
    memcpy(buf, title, n + 1); return ESP_OK;
}
esp_err_t book_navigation_title_cached(size_t position, char *buf, size_t cap) {
    if (s_epub) return book_epub_navigation_title_cached(s_epub, position, buf, cap);
    return book_navigation_title(position, buf, cap);
}
const char *book_navigation_anchor(size_t position) {
    return s_epub ? book_epub_navigation_anchor(s_epub, position) : NULL;
}
size_t book_navigation_source_offset(size_t position) {
    if (s_azw3) return book_kf8_navigation_source_offset(s_azw3, position);
    if (s_mobi) return book_mobi_navigation_source_offset(s_mobi, position);
    if (s_epub) return book_epub_navigation_source_offset(s_epub, position);
    return position < s_book.nav_count ? s_book.nav[position].text_offset : SIZE_MAX;
}
bool book_navigation_txt_position(size_t chapter, size_t text_offset, size_t *position) {
    if (!s_book.nav_count) return false;
    size_t lo = 0, hi = s_book.nav_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const book_txt_nav_t *e = &s_book.nav[mid];
        if (e->part < chapter || (e->part == chapter && e->text_offset <= text_offset)) lo = mid + 1;
        else hi = mid;
    }
    *position = lo ? lo - 1 : SIZE_MAX;
    return true;
}
esp_err_t book_chapter_title(size_t i, char *buf, size_t cap) {
    if (s_azw3) return book_kf8_chapter_title(s_azw3, i, buf, cap);
    if (s_mobi) return book_mobi_chapter_title(s_mobi, i, buf, cap);
    if (s_epub) return book_epub_chapter_title(s_epub, i, buf, cap);
    if (!buf || !cap || i >= s_book.count) return ESP_ERR_INVALID_ARG;
    size_t n = strlen(s_book.entries[i].title);
    if (n >= cap) { buf[0] = 0; return ESP_ERR_INVALID_SIZE; }
    memcpy(buf, s_book.entries[i].title, n + 1); return ESP_OK;
}
esp_err_t book_chapter_title_cached(size_t i, char *buf, size_t cap) {
    if (s_epub) return book_epub_chapter_title_cached(s_epub, i, buf, cap);
    return book_chapter_title(i, buf, cap);
}
esp_err_t book_chapter_source_name(size_t i, char *buf, size_t cap) {
    if (buf && cap) buf[0] = 0;
    if (s_azw3) return book_kf8_chapter_name(s_azw3, i, buf, cap);
    if (s_mobi) return book_mobi_chapter_name(s_mobi, i, buf, cap);
    if (!s_epub) return ESP_ERR_NOT_SUPPORTED;
    return book_epub_chapter_name(s_epub, i, buf, cap);
}
esp_err_t book_chapter_load(size_t i, char **utf8, size_t *len) {
    if (!utf8 || !len) return ESP_ERR_INVALID_ARG;
    *utf8 = NULL; *len = 0;
    if (s_epub || s_mobi || s_azw3) {
        html_text_t text = {0};
        esp_err_t err = s_azw3 ? book_kf8_load_target(s_azw3, i, NULL, SIZE_MAX, NULL, &text) :
            s_mobi ? book_mobi_load_target(s_mobi, i, NULL, SIZE_MAX, NULL, &text) : book_epub_load(s_epub, i, &text);
        if (err != ESP_OK) return err;
        *utf8 = text.utf8; *len = text.len; text.utf8 = NULL;
        html_text_free(&text); return ESP_OK;
    }
    if (!s_book.file || i >= s_book.count) return ESP_ERR_INVALID_ARG;
    return book_txt_load(&s_book, i, utf8, len);
}
esp_err_t book_chapter_load_blocks(size_t i, html_text_t *out) {
    if (!out) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    if (s_azw3) return book_kf8_load_target(s_azw3, i, NULL, SIZE_MAX, NULL, out);
    if (s_mobi) return book_mobi_load_target(s_mobi, i, NULL, SIZE_MAX, NULL, out);
    if (s_epub) return book_epub_load(s_epub, i, out);
    return book_chapter_load(i, &out->utf8, &out->len);
}
esp_err_t book_chapter_load_blocks_anchor(size_t i, const char *anchor,
                                           size_t *anchor_offset, html_text_t *out) {
    return book_chapter_load_blocks_target(i, anchor, SIZE_MAX, anchor_offset, out);
}
esp_err_t book_chapter_load_blocks_target(size_t i, const char *anchor,
                                           size_t source_offset, size_t *text_offset,
                                           html_text_t *out) {
#if CONFIG_READER_PERF
    READER_PERF_SCOPE(READER_PERF_SOURCE);
#endif
    if (text_offset) *text_offset = 0;
    if (s_azw3) return book_kf8_load_target(s_azw3, i, anchor, source_offset, text_offset, out);
    if (s_mobi) return book_mobi_load_target(s_mobi, i, anchor, source_offset, text_offset, out);
    if (s_epub) return book_epub_load_target(s_epub, i, anchor, source_offset, text_offset, out);
    esp_err_t err = book_chapter_load_blocks(i, out);
    // TXT 目录目标已是 UTF-8 字节偏移；不把它当成原文件字节再次转码。
    // TXT navigation targets already use UTF-8 offsets; do not interpret them as source bytes.
    if (err == ESP_OK && s_book.nav_count && source_offset != SIZE_MAX) {
        if (source_offset >= out->len || ((unsigned char)out->utf8[source_offset] & 0xc0) == 0x80) {
            html_text_free(out); return ESP_ERR_INVALID_SIZE;
        }
        if (text_offset) *text_offset = source_offset;
    }
    return err;
}
esp_err_t book_source_resolve_note(size_t current_chapter, const char *href, size_t href_len,
                                   char *out, size_t cap) {
    if (out && cap) out[0] = 0;
    if (s_azw3) return book_kf8_resolve_note(s_azw3, current_chapter, href, href_len, out, cap);
    if (s_epub) return book_epub_resolve_note(s_epub, current_chapter, href, href_len, out, cap);
    if (s_mobi) return book_mobi_resolve_note(s_mobi, current_chapter, href, href_len, out, cap);
    return ESP_ERR_NOT_SUPPORTED;
}
uint32_t book_total_bytes(void) {
    return s_azw3 ? book_kf8_total_bytes(s_azw3) : s_mobi ? book_mobi_total_bytes(s_mobi) :
        s_epub ? book_epub_total_bytes(s_epub) : s_book.total;
}
uint32_t book_chapter_byte_offset(size_t i) {
    if (s_azw3) return book_kf8_chapter_byte_offset(s_azw3, i);
    if (s_mobi) return book_mobi_chapter_byte_offset(s_mobi, i);
    return s_epub ? book_epub_chapter_byte_offset(s_epub, i) : i < s_book.count ? s_book.entries[i].offset : 0;
}
bool book_is_epub_comic(void) { return book_epub_is_comic(s_epub); }
book_kind_t book_kind(void) {
    return s_azw3 ? BOOK_KIND_AZW3 : s_mobi ? BOOK_KIND_MOBI : s_epub ? BOOK_KIND_EPUB : BOOK_KIND_TXT;
}
esp_err_t book_chapter_image(size_t chapter, const char *src, uint8_t **data, size_t *size, bool *png) {
    if (s_azw3) return book_kf8_image(s_azw3, chapter, src, data, size, png);
    if (s_mobi) return book_mobi_image(s_mobi, chapter, src, data, size, png);
    return s_epub ? book_epub_image(s_epub, chapter, src, data, size, png) : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t book_chapter_image_dimensions(size_t chapter, const char *src, unsigned *width, unsigned *height) {
    if (s_azw3) return book_kf8_image_dimensions(s_azw3, chapter, src, width, height);
    if (s_mobi) return book_mobi_image_dimensions(s_mobi, chapter, src, width, height);
    return s_epub ? book_epub_image_dimensions(s_epub, chapter, src, width, height) : ESP_ERR_NOT_SUPPORTED;
}

#if CONFIG_READER_PERF && CONFIG_READER_MEMORY
void book_source_memory_stats(reader_source_memory_stats_t *stats) {
    *stats = (reader_source_memory_stats_t){0};
    stats->txt_index = reader_memory_owned(s_book.entries) + reader_memory_owned(s_book.nav);
    stats->open_files = s_book.file != NULL;
    book_epub_memory_stats(s_epub, stats);
    book_mobi_memory_stats(s_mobi, stats);
    book_kf8_memory_stats(s_azw3, stats);
}
#endif
