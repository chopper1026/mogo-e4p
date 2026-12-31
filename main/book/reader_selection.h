/* SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: GPL-3.0-only
 * 中文：同一正文内的 UTF-8 选区，不持有章节或绘图资源。
 * English: UTF-8 selection within one text buffer without chapter or drawing ownership. */
#pragma once
#include "book_layout.h"
#define READER_SELECTION_BYTES 128u
#define READER_SELECTION_SCALARS 32u

typedef struct {
    bool active, dragging;
    size_t anchor, focus; ///< 本页可见字格 / Visible glyph indices on this page
    uint32_t start, end; ///< 正文中完整的半开字节区间 / Full half-open byte range in the bound text
    bool before, after; ///< 起点在前页、终点在后页 / Start precedes or end follows this page
    size_t word_first, word_last;
    bool extend_word;
    bool dict_eligible; ///< 选区在查词长度上限内 / Within dictionary lookup length cap
    uint32_t generation;
    size_t page;
    char query[READER_SELECTION_BYTES + 1];
} reader_selection_t;
/// 命中字格并返回其章节起始字节偏移。/ Hit-test a glyph cell and return its chapter start byte offset.
bool reader_selection_hit_byte(const book_layout_glyph_t *glyphs, size_t count, int x, int y, uint32_t *byte_off);
/// 按已知章节字节区间选中当前页内对应字格（用于长按已有划线）。/ Select glyphs matching a byte range on the current page.
bool reader_selection_select_range(reader_selection_t *selection, const char *text, size_t length,
    const book_layout_glyph_t *glyphs, size_t count, size_t page, uint32_t generation,
    uint32_t start_byte, uint32_t end_byte);
/// 用新页字格续选，回看已选页时保留两端，失败不改选区。
/// Extend onto a new glyph map or revisit a selected page. Failure leaves the selection intact.
bool reader_selection_turn(reader_selection_t *selection, const char *text, size_t length,
    const book_layout_glyph_t *glyphs, size_t count, size_t page, uint32_t generation);
/// 英文整词或单字起选；所有指针仅本次调用借用。/ Start with a whole English word or one character; pointers are borrowed.
bool reader_selection_begin(reader_selection_t *selection, const char *text, size_t length,
    const book_layout_glyph_t *glyphs, size_t count, size_t page, uint32_t generation, int x, int y);
bool reader_selection_move(reader_selection_t *selection, const char *text, size_t length,
    const book_layout_glyph_t *glyphs, size_t count, int x, int y);
bool reader_selection_range(const reader_selection_t *selection, const book_layout_glyph_t *glyphs,
    size_t count, uint32_t *start, uint32_t *end);
void reader_selection_cancel(reader_selection_t *selection);
/// 严格 UTF-8 检查并计数；错误返回 0。/ Strict UTF-8 validation and scalar count; zero on failure.
size_t reader_selection_utf8(const char *text, size_t bytes);
/// 逐字查询保留组合符，返回下一个字节位置；末尾返回 0。/ Per-character lookup keeps combining marks and returns the next byte offset, or zero at the end.
size_t reader_selection_character(const char *text, size_t offset, char output[READER_SELECTION_BYTES + 1]);

/// 英文词库键；不支持的选区返回 false，原选区不变。/ English index key; reject unsupported ranges without changing the original selection.
bool reader_selection_english_key(const char *text, char output[READER_SELECTION_BYTES + 1]);
