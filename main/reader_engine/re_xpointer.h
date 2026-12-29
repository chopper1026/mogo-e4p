/*
 * SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: GPL-3.0-only
 * 中文：结构化章内定位和固定 60 字节编码，与字号、排版及设备无关。
 * English: Structured chapter locations and a fixed 60-byte encoding independent of layout and device.
 */
#pragma once
#include "re_dom.h"

#include "re_xpointer_wire.h"

typedef enum {
    RE_XP_MISSING, ///< 无有效定位 / No usable target
    RE_XP_EXACT, ///< 结构与偏移吻合 / Exact path and offset
    RE_XP_NEARBY, ///< 在剩余结构内调整 / Adjusted within surviving structure
    RE_XP_HINT, ///< 使用文本偏移推断 / Mapped using text hint
} re_xp_match_t;

typedef struct {
    uint32_t node, offset; ///< 节点及 UTF-8 字节偏移 / Node and UTF-8 byte offset
    re_xp_match_t match; ///< 解析可信度 / Resolution confidence
} re_xp_target_t;

/// 为元素或 UTF-8 字符边界建立定位；过深路径转换为同章偏移提示，不截断成错误路径。
/// Point at an element or UTF-8 boundary. An overlong path becomes a same-fragment hint, never a truncated path.
bool re_xpointer_make(const re_dom_t *dom, uint16_t fragment, uint32_t node, uint32_t offset, re_xpointer_t *out);
bool re_xpointer_from_text(const re_dom_t *dom, uint16_t fragment, uint32_t logical, re_xpointer_t *out);
/// 在给定片段的树上解析；未知片段、无效编码或无锚点的空文档为 MISSING。
/// Resolve against this fragment; wrong fragment, invalid encoding or an unanchored empty tree is MISSING.
/// 混合分支的标记仅由兼容桥校验，通用解析拒绝。/ Only the compatibility bridge may verify the hybrid namespace; generic resolution rejects it.
re_xp_target_t re_xpointer_resolve(const re_dom_t *dom, uint16_t fragment, const re_xpointer_t *xp);
/// 同一只读 DOM 的批量解析游标。首次使用及切换 DOM 前清零，不持有节点指针。
/// Cursor for a batch on one immutable DOM. Zero before use and when changing DOMs. Holds no node pointers.
typedef struct {
    uint32_t child[RE_XP_PATH_MAX_BYTES]; ///< 每层最近命中的子节点 / Most recently resolved child at each depth
} re_xp_cursor_t;
/// 顺序解析与单次解析采用相同验证，回退或换父节点时从该层起点重查。
/// Retain ordinary validation. Restart the level on backward seeks or parent changes.
re_xp_target_t re_xpointer_resolve_next(const re_dom_t *dom,uint16_t fragment,const re_xpointer_t *xp,re_xp_cursor_t *cursor);
/// 人类可读路径保持题签名；片段和同名层级在字符串中均一起，末尾为 UTF-8 字节而非字符数。
/// Readable typed path; displayed fragment and typed sibling ordinals are one-based, with a trailing UTF-8 byte offset.
/// 混合分支标记仅支持二进制协议，不格式化成无来源的路径。/ The hybrid flag is wire-only; do not format it as an originless path.
bool re_xpointer_format(const re_dom_t *dom, const re_xpointer_t *xp, char *out, size_t cap);
bool re_xpointer_parse(const re_dom_t *dom, const char *value, re_xpointer_t *out);
