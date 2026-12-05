/* SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: GPL-3.0-only
 * 中文：不执行脚本、不访问文件系统路径；所有内部资源均改写为有界 kf8-<rec> 标识。
 * English: No script execution or filesystem path access; all internal resources map to bounded kf8-<rec> IDs.
 */
#include "book_kf8_markup.h"
#include "book_mobi_markup.h"
#include "esp_heap_caps.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static void *psram_alloc(size_t size) { return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

bool book_kf8_parse_base32(const char *s, size_t len, uint32_t *out) {
    if (!s || !len || len > 16u || !out) return false;
    uint32_t value = 0;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        uint32_t digit;
        if (c >= '0' && c <= '9') digit = (uint32_t)(c - '0');
        else if (c >= 'A' && c <= 'V') digit = (uint32_t)(c - 'A' + 10u);
        else if (c >= 'a' && c <= 'v') digit = (uint32_t)(c - 'a' + 10u);
        else return false;
        if (value > (UINT32_MAX - digit) / 32u) return false;
        value = value * 32u + digit;
    }
    *out = value;
    return true;
}

static bool ascii_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static bool has_word(const char *s, size_t len, const char *word) {
    size_t wn = strlen(word);
    size_t i = 0;
    while (i < len) {
        while (i < len && ascii_space((unsigned char)s[i])) ++i;
        size_t start = i;
        while (i < len && !ascii_space((unsigned char)s[i])) ++i;
        if (i - start == wn && !strncasecmp(s + start, word, wn)) return true;
    }
    return false;
}

static bool contains_ci(const char *s, size_t len, const char *needle) {
    size_t nn = strlen(needle);
    if (!nn || len < nn) return false;
    for (size_t i = 0; i + nn <= len; ++i) {
        if (!strncasecmp(s + i, needle, nn)) return true;
    }
    return false;
}

/* 中文：从形如 kindle:embed:0005?mime=image/jpeg 的 URI 中提取 1-based 资源号并映射 PDB 记录号。
 * English: Extract a 1-based resource index from kindle:embed:XXXX... and resolve its PDB record index. */
static bool resolve_embed_uri(const char *uri, size_t len, uint32_t first_image,
                              uint32_t records, uint32_t boundary, uint32_t *out_rec) {
    if (len < 14u || strncasecmp(uri, "kindle:embed:", 13) != 0) return false;
    const char *p = uri + 13;
    size_t rem = len - 13u;
    size_t token_len = 0;
    while (token_len < rem && p[token_len] != '?' && p[token_len] != '#' &&
           !ascii_space((unsigned char)p[token_len])) {
        ++token_len;
    }
    uint32_t num = 0;
    if (!book_kf8_parse_base32(p, token_len, &num) || !num) return false;
    if (first_image >= records || num - 1u >= records - first_image) return false;
    uint32_t rec = first_image + (num - 1u);
    if (rec == boundary) return false;
    *out_rec = rec;
    return true;
}

/* 中文：从 kindle:flow:XXXX... 中解析流序号（>= 1）。
 * English: Parse a nonzero FDST flow index from kindle:flow:XXXX.... */
static bool parse_flow_uri(const char *uri, size_t len, uint32_t *out_flow) {
    if (len < 13u || strncasecmp(uri, "kindle:flow:", 12) != 0) return false;
    const char *p = uri + 12;
    size_t rem = len - 12u;
    size_t token_len = 0;
    while (token_len < rem && p[token_len] != '?' && p[token_len] != '#' &&
           !ascii_space((unsigned char)p[token_len])) {
        ++token_len;
    }
    uint32_t flow = 0;
    if (!book_kf8_parse_base32(p, token_len, &flow) || !flow) return false;
    *out_flow = flow;
    return true;
}

/* 中文：解析 kindle:pos:fid:XXXX:off:YYYYYYYYYY。
 * English: Parse kindle:pos:fid:XXXX:off:YYYYYYYYYY. */
static bool parse_pos_uri(const char *uri, size_t len, uint32_t *out_fid, uint32_t *out_off) {
    if (len < 21u || strncasecmp(uri, "kindle:pos:fid:", 15) != 0) return false;
    const char *fid_s = uri + 15;
    const char *end = uri + len;
    const char *colon = memchr(fid_s, ':', (size_t)(end - fid_s));
    if (!colon || (size_t)(end - colon) < 6u || strncasecmp(colon, ":off:", 5) != 0) return false;
    const char *off_s = colon + 5;
    size_t off_len = 0;
    while (off_s + off_len < end && off_s[off_len] != '?' && off_s[off_len] != '#' &&
           !ascii_space((unsigned char)off_s[off_len])) {
        ++off_len;
    }
    return book_kf8_parse_base32(fid_s, (size_t)(colon - fid_s), out_fid) &&
           book_kf8_parse_base32(off_s, off_len, out_off);
}

size_t book_kf8_css_flows(const char *html, size_t len, uint16_t *flows, size_t cap, bool *overflow) {
    if (overflow) *overflow = false;
    if (!html || !len || !flows || !cap) return 0;
    size_t count = 0;
    const char *at = html;
    const char *end = html + len;
    while (at < end) {
        const char *lt = memchr(at, '<', (size_t)(end - at));
        if (!lt) break;
        mobi_token_t t;
        size_t used = book_mobi_token(lt, (size_t)(end - lt), true, &t);
        if (!used) break;
        at = lt + used;
        if (!t.tag || t.comment) continue;
        if (t.closing && !strcmp(t.name, "head")) break;
        if (!t.closing && !strcmp(t.name, "body")) break;
        if (t.closing || strcmp(t.name, "link") != 0) continue;
        const char *href = NULL, *rel = NULL, *type = NULL;
        size_t href_len = 0, rel_len = 0, type_len = 0;
        if (!book_mobi_attr(&t, "href", &href, &href_len) || !href_len) continue;
        bool is_css = false;
        if (book_mobi_attr(&t, "rel", &rel, &rel_len) && has_word(rel, rel_len, "stylesheet")) is_css = true;
        if (!is_css && book_mobi_attr(&t, "type", &type, &type_len) &&
            type_len == 8u && !strncasecmp(type, "text/css", 8)) is_css = true;
        if (!is_css && contains_ci(href, href_len, "mime=text/css")) is_css = true;
        if (!is_css) continue;
        uint32_t flow = 0;
        if (!parse_flow_uri(href, href_len, &flow) || flow > UINT16_MAX) continue;
        if (count < cap) flows[count++] = (uint16_t)flow;
        else if (overflow) *overflow = true;
    }
    return count;
}

typedef struct { char *s; size_t len, cap; } buf_t;

static bool buf_append(buf_t *b, const char *s, size_t len, size_t max_bytes) {
    if (len > max_bytes - b->len) return false;
    size_t need = b->len + len + 1u;
    if (need > b->cap) {
        size_t cap = b->cap ? b->cap * 2u : 4096u;
        if (cap < need) cap = need + 4096u;
        if (cap > max_bytes + 1u) cap = max_bytes + 1u;
        char *next = heap_caps_realloc(b->s, cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!next) return false;
        b->s = next;
        b->cap = cap;
    }
    if (len) memcpy(b->s + b->len, s, len);
    b->len += len;
    b->s[b->len] = 0;
    return true;
}

esp_err_t book_kf8_rewrite_css(const char *css, size_t len, uint32_t first_image,
                               uint32_t records, uint32_t boundary,
                               char **out, size_t *out_len) {
    if (!out || !out_len) return ESP_ERR_INVALID_ARG;
    *out = NULL;
    *out_len = 0;
    if (!css || !len) return ESP_OK;
    if (len > KF8_CSS_TOTAL_MAX) return ESP_ERR_INVALID_SIZE;
    buf_t b = {0};
    char quote = 0;
    bool comment = false;
    size_t i = 0;
    while (i < len) {
        if (!quote && !comment && i + 4u <= len && !strncasecmp(css + i, "url(", 4) &&
            (!i || !(isalnum((unsigned char)css[i - 1u]) || css[i - 1u] == '_' || css[i - 1u] == '-'))) {
            size_t at = i + 4u;
            while (at < len && ascii_space((unsigned char)css[at])) ++at;
            char q = at < len && (css[at] == '\'' || css[at] == '"') ? css[at++] : 0;
            size_t start = at;
            while (at < len && (q ? css[at] != q : css[at] != ')')) ++at;
            size_t stop = at;
            if (q && at < len) ++at;
            while (at < len && ascii_space((unsigned char)css[at])) ++at;
            while (stop > start && ascii_space((unsigned char)css[stop - 1u])) --stop;
            uint32_t rec = 0;
            if (at < len && css[at] == ')' &&
                resolve_embed_uri(css + start, stop - start, first_image, records, boundary, &rec)) {
                char rep[48];
                int n = snprintf(rep, sizeof(rep), "url('kf8-%u')", (unsigned)rec);
                if (n <= 0 || !buf_append(&b, rep, (size_t)n, KF8_CSS_TOTAL_MAX)) {
                    free(b.s);
                    return ESP_ERR_NO_MEM;
                }
                i = at + 1u;
                continue;
            }
        }
        char c = css[i++];
        if (!buf_append(&b, &c, 1u, KF8_CSS_TOTAL_MAX)) {
            free(b.s);
            return ESP_ERR_NO_MEM;
        }
        if (comment) {
            if (c == '/' && i >= 2u && css[i - 2u] == '*') comment = false;
        } else if (quote) {
            if (c == '\\' && i < len) {
                char esc = css[i++];
                if (!buf_append(&b, &esc, 1u, KF8_CSS_TOTAL_MAX)) {
                    free(b.s);
                    return ESP_ERR_NO_MEM;
                }
            } else if (c == quote) {
                quote = 0;
            }
        } else if (c == '/' && i < len && css[i] == '*') {
            comment = true;
        } else if (c == '\'' || c == '"') {
            quote = c;
        }
    }
    *out = b.s;
    *out_len = b.len;
    return ESP_OK;
}

/* 中文：在 SVG 辅助流中查找首个位图 <image xlink:href="kindle:embed:...">。
 * English: Locate the first raster <image xlink:href="kindle:embed:..."> inside an SVG flow. */
static bool svg_extract_embed(const char *svg, size_t len, uint32_t first_image,
                              uint32_t records, uint32_t boundary, uint32_t *out_rec) {
    const char *at = svg, *end = svg + len;
    while (at < end) {
        const char *lt = memchr(at, '<', (size_t)(end - at));
        if (!lt) break;
        mobi_token_t t;
        size_t used = book_mobi_token(lt, (size_t)(end - lt), true, &t);
        if (!used) break;
        at = lt + used;
        if (!t.tag || t.comment || t.closing) continue;
        if (strcmp(t.name, "image") != 0 && strcmp(t.name, "svg:image") != 0) continue;
        const char *val = NULL;
        size_t vlen = 0;
        if ((book_mobi_attr(&t, "xlink:href", &val, &vlen) ||
             book_mobi_attr(&t, "href", &val, &vlen)) &&
            resolve_embed_uri(val, vlen, first_image, records, boundary, out_rec)) {
            return true;
        }
    }
    return false;
}

static const kf8_chapter_frag_t *find_frag(const kf8_chapter_frag_t *frags, size_t count, uint32_t fid) {
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (frags[mid].frag_id < fid) lo = mid + 1u;
        else hi = mid;
    }
    return lo < count && frags[lo].frag_id == fid ? &frags[lo] : NULL;
}

typedef struct { uint32_t raw, effective; } target_t;
static int compare_target(const void *a, const void *b) {
    uint32_t x = ((const target_t *)a)->raw, y = ((const target_t *)b)->raw;
    return (x > y) - (x < y);
}

static esp_err_t append_decoded(buf_t *out, const char *s, size_t len, uint32_t encoding) {
    if (!len) return ESP_OK;
    if (encoding == 65001u) {
        if (!book_mobi_utf8(s, len)) return ESP_ERR_INVALID_RESPONSE;
        return buf_append(out, s, len, HTML_TEXT_MAX_BYTES) ? ESP_OK : ESP_ERR_NO_MEM;
    }
    char *utf8 = NULL;
    size_t bytes = 0;
    esp_err_t err = book_mobi_decode(s, len, encoding, &utf8, &bytes);
    if (err != ESP_OK) return err;
    bool ok = buf_append(out, utf8, bytes, HTML_TEXT_MAX_BYTES);
    free(utf8);
    return ok ? ESP_OK : ESP_ERR_NO_MEM;
}

/* 中文：仅替换标签内单个属性值，完整保留其余属性（class/id/aid/style 与自闭合形态）。
 * English: Replace one attribute's value in place while preserving class/id/aid/style and self-closing syntax. */
static esp_err_t append_tag_replace_span(buf_t *out, const mobi_token_t *t, uint32_t encoding,
                                         const char *val, size_t vlen, const char *replacement) {
    size_t prefix = (size_t)(val - t->bytes);
    size_t suffix_start = prefix + vlen;
    esp_err_t err = append_decoded(out, t->bytes, prefix, encoding);
    if (err != ESP_OK) return err;
    size_t rlen = strlen(replacement);
    if (rlen && !buf_append(out, replacement, rlen, HTML_TEXT_MAX_BYTES)) return ESP_ERR_NO_MEM;
    return append_decoded(out, t->bytes + suffix_start, t->len - suffix_start, encoding);
}

esp_err_t book_kf8_markup(const char *raw, size_t len, uint32_t encoding,
                          uint32_t first_image, uint32_t records, uint32_t boundary,
                          const kf8_chapter_frag_t *frags, size_t frag_count,
                          kf8_read_flow_fn read_flow, void *flow_ctx,
                          const char *css, size_t css_len,
                          const char *anchor, size_t source_offset,
                          size_t *text_offset, html_text_t *out) {
    if (!out) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    if (text_offset) *text_offset = 0;
    if ((!raw && len) || len > HTML_TEXT_MAX_BYTES) return ESP_ERR_INVALID_SIZE;

    target_t *targets = psram_alloc((KF8_ANCHOR_TARGET_MAX + 1u) * sizeof(*targets));
    if (!targets) return ESP_ERR_NO_MEM;
    size_t target_count = 0;
    if (source_offset < len) targets[target_count++].raw = (uint32_t)source_offset;

    /* 中文：第一遍收集全部同章 kindle:pos 链接目标偏移。
     * English: Pass 1 collects all same-chapter kindle:pos link target offsets. */
    mobi_token_t t;
    for (size_t at = 0; at < len;) {
        size_t n = book_mobi_token(raw + at, len - at, true, &t);
        if (!n) break;
        if (t.tag && t.len > MOBI_TAG_MAX) {
            free(targets);
            return ESP_ERR_INVALID_SIZE;
        }
        const char *v = NULL;
        size_t vn = 0;
        if (t.tag && !t.closing && !t.comment && !strcmp(t.name, "a") &&
            book_mobi_attr(&t, "href", &v, &vn)) {
            uint32_t fid = 0, foff = 0;
            if (parse_pos_uri(v, vn, &fid, &foff)) {
                const kf8_chapter_frag_t *frag = find_frag(frags, frag_count, fid);
                if (frag && foff <= frag->len && frag->assembled_off < len) {
                    uint32_t pos = frag->assembled_off + foff;
                    if (pos >= len) pos = (uint32_t)(len - 1u);
                    if (target_count < KF8_ANCHOR_TARGET_MAX + 1u) {
                        targets[target_count++].raw = pos;
                    }
                }
            }
        }
        at += n;
    }

    if (target_count > 1u) {
        qsort(targets, target_count, sizeof(*targets), compare_target);
        size_t unique = 1u;
        for (size_t i = 1u; i < target_count; ++i) {
            if (targets[i].raw != targets[unique - 1u].raw) targets[unique++] = targets[i];
        }
        target_count = unique;
    }

    /* 中文：保留原字节偏移作合成锚点 ID，插入位置向前回退到标签、字符或实体边界。
     * English: Retain raw offsets as synthetic anchor IDs while inserting at safe tag/char/entity bounds. */
    size_t mapped = 0;
    for (size_t at = 0; at < len && mapped < target_count;) {
        size_t n = book_mobi_token(raw + at, len - at, true, &t);
        if (!n) break;
        while (mapped < target_count && targets[mapped].raw < at + n) {
            size_t pos = targets[mapped].raw;
            if (t.tag) {
                pos = at;
            } else {
                if (encoding == 65001u) {
                    while (pos > at && ((uint8_t)raw[pos] & 0xc0u) == 0x80u) --pos;
                }
                size_t begin = pos > at + 32u ? pos - 32u : at;
                for (size_t j = pos; j > begin;) {
                    char c = raw[--j];
                    if (c == ';' || ascii_space((unsigned char)c)) break;
                    if (c == '&') { pos = j; break; }
                }
            }
            targets[mapped++].effective = (uint32_t)pos;
        }
        at += n;
    }

    buf_t normalized = {0};
    size_t next = 0;
    esp_err_t err = ESP_OK;
    for (size_t at = 0; at < len;) {
        size_t n = book_mobi_token(raw + at, len - at, true, &t);
        if (!n) break;
        while (next < target_count && targets[next].effective <= at) {
            char id[48];
            int count = snprintf(id, sizeof(id), "<a id=\"kf8-%u\"></a>", (unsigned)targets[next++].raw);
            if (count <= 0 || !buf_append(&normalized, id, (size_t)count, HTML_TEXT_MAX_BYTES)) {
                err = ESP_ERR_NO_MEM;
                goto done;
            }
        }
        if (!t.tag && next < target_count && targets[next].effective < at + n) {
            n = targets[next].effective - at;
        }

        const char *v = NULL;
        size_t vn = 0;
        if (t.tag && !t.comment && !strcmp(t.name, "mbp:pagebreak")) {
            if (!buf_append(&normalized, "<br/>", 5u, HTML_TEXT_MAX_BYTES)) {
                err = ESP_ERR_NO_MEM;
                goto done;
            }
        } else if (t.tag && !t.comment && !t.closing &&
                   (!strcmp(t.name, "img") || !strcmp(t.name, "image") || !strcmp(t.name, "svg:image"))) {
            const char *attr = NULL;
            if (book_mobi_attr(&t, "src", &v, &vn)) attr = "src";
            else if (book_mobi_attr(&t, "xlink:href", &v, &vn)) attr = "xlink:href";
            else if (book_mobi_attr(&t, "href", &v, &vn)) attr = "href";
            if (attr) {
                uint32_t rec = 0, flow = 0;
                char rep[32] = "";
                if (resolve_embed_uri(v, vn, first_image, records, boundary, &rec)) {
                    snprintf(rep, sizeof(rep), "kf8-%u", (unsigned)rec);
                    err = append_tag_replace_span(&normalized, &t, encoding, v, vn, rep);
                } else if (parse_flow_uri(v, vn, &flow) && read_flow) {
                    char *svg = NULL;
                    size_t svg_len = 0;
                    esp_err_t ferr = read_flow(flow_ctx, flow, &svg, &svg_len, KF8_SVG_FLOW_MAX);
                    if (ferr == ESP_OK && svg &&
                        svg_extract_embed(svg, svg_len, first_image, records, boundary, &rec)) {
                        snprintf(rep, sizeof(rep), "kf8-%u", (unsigned)rec);
                    }
                    free(svg);
                    err = append_tag_replace_span(&normalized, &t, encoding, v, vn, rep);
                } else if (vn >= 7u && !strncasecmp(v, "kindle:", 7)) {
                    err = append_tag_replace_span(&normalized, &t, encoding, v, vn, "");
                } else {
                    err = append_decoded(&normalized, t.bytes, n, encoding);
                }
            } else if (!strcmp(t.name, "img") && book_mobi_attr(&t, "recindex", &v, &vn)) {
                uint32_t num = 0;
                char rep[48];
                int count;
                if (book_mobi_number(v, vn, &num) && num && first_image < records &&
                    num - 1u < records - first_image && first_image + num - 1u != boundary) {
                    count = snprintf(rep, sizeof(rep), "<img src=\"kf8-%u\"/>", (unsigned)(first_image + num - 1u));
                } else {
                    count = snprintf(rep, sizeof(rep), " ");
                }
                if (count <= 0 || !buf_append(&normalized, rep, (size_t)count, HTML_TEXT_MAX_BYTES)) {
                    err = ESP_ERR_NO_MEM;
                }
            } else {
                err = append_decoded(&normalized, t.bytes, n, encoding);
            }
            if (err != ESP_OK) goto done;
        } else if (t.tag && !t.comment && !t.closing && !strcmp(t.name, "a") &&
                   book_mobi_attr(&t, "href", &v, &vn) && vn >= 7u && !strncasecmp(v, "kindle:", 7)) {
            uint32_t fid = 0, foff = 0;
            char rep[48] = "";
            if (parse_pos_uri(v, vn, &fid, &foff)) {
                const kf8_chapter_frag_t *frag = find_frag(frags, frag_count, fid);
                if (frag && foff <= frag->len && frag->assembled_off < len) {
                    uint32_t pos = frag->assembled_off + foff;
                    if (pos >= len) pos = (uint32_t)(len - 1u);
                    snprintf(rep, sizeof(rep), "#kf8-%u", (unsigned)pos);
                } else {
                    /* 中文：跨章定位改写为内部 kf8-pos:fid:off，不泄露原始 kindle: URI，供按需脚注弹层使用。
                     * English: Rewrite cross-chapter targets to internal kf8-pos:fid:off for on-demand note sheets. */
                    snprintf(rep, sizeof(rep), "kf8-pos:%u:%u", (unsigned)fid, (unsigned)foff);
                }
            }
            err = append_tag_replace_span(&normalized, &t, encoding, v, vn, rep);
            if (err != ESP_OK) goto done;
        } else {
            err = append_decoded(&normalized, raw + at, n, encoding);
            if (err != ESP_OK) goto done;
        }
        at += n;
    }

    char target_id[48];
    if ((!anchor || !*anchor) && source_offset < len) {
        snprintf(target_id, sizeof(target_id), "kf8-%u", (unsigned)source_offset);
        anchor = target_id;
    }
    err = html_to_blocks_with_css_target(normalized.s ? normalized.s : "", normalized.len,
                                         css, css_len, NULL, anchor, SIZE_MAX, text_offset, out);

done:
    free(targets);
    free(normalized.s);
    return err;
}
