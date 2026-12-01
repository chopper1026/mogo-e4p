/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：按需仅从 SD 卡读取字体头、目标码点 cmap、少量 hmtx/loca/glyf 拼装精简子集 SFNT，
 * 复用 ttf_font 光栅化为紧凑 4bpp 预览并驻留有界 PSRAM LRU 缓存，不触碰任何活动字体槽。
 * English: On-demand subset preview builder reading only the SFNT header, targeted cmap lookups,
 * and needed hmtx/loca/glyf bytes into a minimal synthetic SFNT, rasterized via ttf_font into a
 * bounded PSRAM LRU cache without touching any live font slot.
 */

#include "ttf_font_preview.h"
#include "ttf_font.h"

#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "epdiy.h"
#include "esp_heap_caps.h"

/* ---- 调参 / Tunables ---- */
#define PREVIEW_WIN_SIZE 4096u
#define PREVIEW_WIN_SLOTS 8u
#define PREVIEW_MAX_TABLES 64u
#define PREVIEW_MAX_CMAP_RECORDS 64u
#define PREVIEW_MAX_CHARS 32u
#define PREVIEW_MAX_GLYPHS 64u
#define PREVIEW_MAX_SINGLE_GLYF 16384u
#define PREVIEW_GLYF_ARENA_MAX 65536u
#define PREVIEW_CACHE_LIMIT (192u * 1024u)
#define PREVIEW_CACHE_MAX_ENTRIES 96u

/* ---- 字节序与 UTF-8 / Endian and UTF-8 ---- */
static uint16_t be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

static void put_be16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void put_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t align4(uint32_t v) {
    return (v + 3u) & ~3u;
}

static uint32_t decode_utf8(const char **cursor) {
    const uint8_t *p = (const uint8_t *)*cursor;
    if (p[0] == 0) return 0;
    if (p[0] < 0x80) {
        *cursor += 1;
        return p[0];
    }
    if ((p[0] & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        *cursor += 2;
        return ((uint32_t)(p[0] & 0x1F) << 6) | (p[1] & 0x3F);
    }
    if ((p[0] & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        *cursor += 3;
        return ((uint32_t)(p[0] & 0x0F) << 12) |
               ((uint32_t)(p[1] & 0x3F) << 6) |
               (p[2] & 0x3F);
    }
    if ((p[0] & 0xF8) == 0xF0 && (p[1] & 0xC0) == 0x80 &&
        (p[2] & 0xC0) == 0x80 && (p[3] & 0xC0) == 0x80) {
        *cursor += 4;
        return ((uint32_t)(p[0] & 0x07) << 18) |
               ((uint32_t)(p[1] & 0x3F) << 12) |
               ((uint32_t)(p[2] & 0x3F) << 6) |
               (p[3] & 0x3F);
    }
    *cursor += 1;
    return 0xFFFD;
}

/* ---- 8×4 KiB 临时 LRU 读窗 / 8x4 KiB scratch LRU read window ---- */
typedef struct {
    int fd;
    uint32_t file_size;
    uint32_t file_pos;
    uint8_t *win;
    uint32_t win_base[PREVIEW_WIN_SLOTS];
    uint32_t win_len[PREVIEW_WIN_SLOTS];
    uint32_t win_age[PREVIEW_WIN_SLOTS];
    uint32_t clock;
} preview_reader_t;

static bool reader_read_exact(preview_reader_t *r, uint32_t off, void *dst, size_t n) {
    if (n == 0) return true;
    if ((uint64_t)off + n > r->file_size) return false;
    if (r->file_pos != off) {
        if (lseek(r->fd, (off_t)off, SEEK_SET) < 0) {
            r->file_pos = UINT32_MAX;
            return false;
        }
        r->file_pos = off;
    }
    uint8_t *out = dst;
    size_t done = 0;
    while (done < n) {
        size_t chunk = n - done;
        if (chunk > 16384u) chunk = 16384u;
        ssize_t got = read(r->fd, out + done, chunk);
        if (got <= 0) {
            r->file_pos = UINT32_MAX;
            return false;
        }
        done += (size_t)got;
        r->file_pos = off + (uint32_t)done;
    }
    return true;
}

static int reader_fetch_slot(preview_reader_t *r, uint32_t base) {
    for (unsigned i = 0; i < PREVIEW_WIN_SLOTS; ++i) {
        if (r->win_len[i] > 0 && r->win_base[i] == base) {
            r->win_age[i] = ++r->clock;
            return (int)i;
        }
    }
    if (base >= r->file_size) return -1;
    unsigned victim = 0;
    for (unsigned i = 0; i < PREVIEW_WIN_SLOTS; ++i) {
        if (r->win_len[i] == 0) {
            victim = i;
            break;
        }
        if (r->win_age[i] < r->win_age[victim]) victim = i;
    }
    size_t want = r->file_size - base;
    if (want > PREVIEW_WIN_SIZE) want = PREVIEW_WIN_SIZE;
    uint8_t *dst = r->win + (size_t)victim * PREVIEW_WIN_SIZE;
    if (!reader_read_exact(r, base, dst, want)) {
        r->win_len[victim] = 0;
        return -1;
    }
    r->win_base[victim] = base;
    r->win_len[victim] = (uint32_t)want;
    r->win_age[victim] = ++r->clock;
    return (int)victim;
}

static bool reader_read_at(preview_reader_t *r, uint32_t off, void *dst, size_t n) {
    if (n == 0) return true;
    if ((uint64_t)off + n > r->file_size) return false;
    if (n > PREVIEW_WIN_SIZE) {
        return reader_read_exact(r, off, dst, n);
    }
    uint8_t *out = dst;
    uint32_t pos = off;
    size_t left = n;
    while (left > 0) {
        uint32_t base = pos & ~(PREVIEW_WIN_SIZE - 1u);
        uint32_t skip = pos - base;
        int slot = reader_fetch_slot(r, base);
        if (slot < 0 || skip >= r->win_len[slot]) return false;
        size_t take = r->win_len[slot] - skip;
        if (take > left) take = left;
        memcpy(out, r->win + (size_t)slot * PREVIEW_WIN_SIZE + skip, take);
        out += take;
        pos += (uint32_t)take;
        left -= take;
    }
    return true;
}

static bool reader_be16(preview_reader_t *r, uint32_t off, uint16_t *out) {
    uint8_t buf[2];
    if (!reader_read_at(r, off, buf, sizeof(buf))) return false;
    *out = be16(buf);
    return true;
}

/* ---- 目标码点 cmap 查表 / Targeted cmap lookup ---- */
typedef struct {
    uint32_t sub_off;
    uint32_t sub_end;
    uint16_t format;
    uint32_t num_groups;     // format 12
    uint16_t seg_count;      // format 4
    uint32_t end_off;        // format 4
    uint32_t start_off;      // format 4
    uint32_t delta_off;      // format 4
    uint32_t range_off;      // format 4
    uint16_t first_code;     // format 6
    uint16_t entry_count;    // format 6
} preview_cmap_t;

static bool preview_cmap_init(preview_reader_t *r, uint32_t cmap_off, uint32_t cmap_len,
                              preview_cmap_t *out) {
    memset(out, 0, sizeof(*out));
    if (cmap_len < 12 || (uint64_t)cmap_off + cmap_len > r->file_size) return false;
    uint8_t hdr[4];
    if (!reader_read_at(r, cmap_off, hdr, sizeof(hdr))) return false;
    uint16_t num_tables = be16(hdr + 2);
    if (num_tables == 0) return false;
    if (num_tables > PREVIEW_MAX_CMAP_RECORDS) num_tables = PREVIEW_MAX_CMAP_RECORDS;

    int best_prio = 0;
    uint32_t best_off = 0;
    uint16_t best_fmt = 0;
    for (uint16_t i = 0; i < num_tables; ++i) {
        uint8_t rec[8];
        if (!reader_read_at(r, cmap_off + 4u + (uint32_t)i * 8u, rec, sizeof(rec))) return false;
        uint16_t platform = be16(rec);
        uint16_t encoding = be16(rec + 2);
        uint32_t rel = be32(rec + 4);
        int prio = 0;
        if (platform == 3 && encoding == 10) prio = 4;
        else if (platform == 0 && encoding == 4) prio = 3;
        else if (platform == 3 && encoding == 1) prio = 2;
        else if (platform == 0 && (encoding == 3 || encoding == 1 || encoding == 0)) prio = 1;
        if (prio < best_prio) continue;
        if (rel > cmap_len || cmap_len - rel < 8u) continue;
        uint16_t fmt = 0;
        if (!reader_be16(r, cmap_off + rel, &fmt)) continue;
        if (fmt != 12 && fmt != 4 && fmt != 6 && fmt != 0) continue;
        // 同优先级优先 Format 12，兼容 BMP 外汉字。/ Prefer Format 12 on ties for full Unicode coverage.
        if (prio == best_prio && fmt != 12 && best_fmt == 12) continue;
        best_prio = prio;
        best_off = cmap_off + rel;
        best_fmt = fmt;
    }
    if (best_prio == 0) return false;

    out->sub_off = best_off;
    out->sub_end = cmap_off + cmap_len;
    out->format = best_fmt;
    if (best_fmt == 12) {
        uint8_t f12[16];
        if (!reader_read_at(r, best_off, f12, sizeof(f12))) return false;
        uint32_t len = be32(f12 + 4);
        uint32_t groups = be32(f12 + 12);
        if (len < 16u || groups == 0 || (uint64_t)groups * 12u > out->sub_end - (best_off + 16u)) {
            return false;
        }
        out->num_groups = groups;
        return true;
    }
    if (best_fmt == 4) {
        uint8_t f4[14];
        if (!reader_read_at(r, best_off, f4, sizeof(f4))) return false;
        uint16_t seg_x2 = be16(f4 + 6);
        if (seg_x2 < 2u || (seg_x2 & 1u) != 0) return false;
        uint32_t need = 14u + (uint32_t)seg_x2 * 4u + 2u;
        if (need > out->sub_end - best_off) return false;
        out->seg_count = (uint16_t)(seg_x2 / 2u);
        out->end_off = best_off + 14u;
        out->start_off = out->end_off + seg_x2 + 2u;
        out->delta_off = out->start_off + seg_x2;
        out->range_off = out->delta_off + seg_x2;
        return true;
    }
    if (best_fmt == 6) {
        uint8_t f6[10];
        if (!reader_read_at(r, best_off, f6, sizeof(f6))) return false;
        out->first_code = be16(f6 + 6);
        out->entry_count = be16(f6 + 8);
        return (uint64_t)out->entry_count * 2u <= out->sub_end - (best_off + 10u);
    }
    return out->sub_end - best_off >= 262u;
}

static uint16_t preview_cmap_lookup(preview_reader_t *r, const preview_cmap_t *cm,
                                    uint32_t cp, uint16_t num_glyphs) {
    uint32_t gid = 0;
    if (cm->format == 12) {
        uint32_t lo = 0, hi = cm->num_groups;
        while (lo < hi) {
            uint32_t mid = lo + (hi - lo) / 2u;
            uint8_t rec[12];
            if (!reader_read_at(r, cm->sub_off + 16u + mid * 12u, rec, sizeof(rec))) return 0;
            uint32_t start = be32(rec);
            uint32_t end = be32(rec + 4);
            if (cp < start) {
                hi = mid;
            } else if (cp > end) {
                lo = mid + 1u;
            } else {
                gid = be32(rec + 8) + (cp - start);
                break;
            }
        }
    } else if (cm->format == 4) {
        if (cp > 0xFFFFu) return 0;
        uint32_t lo = 0, hi = cm->seg_count;
        while (lo < hi) {
            uint32_t mid = lo + (hi - lo) / 2u;
            uint16_t end_code = 0;
            if (!reader_be16(r, cm->end_off + mid * 2u, &end_code)) return 0;
            if (cp <= end_code) hi = mid;
            else lo = mid + 1u;
        }
        if (lo < cm->seg_count) {
            uint16_t start_code = 0, delta_u = 0, range_off = 0;
            if (!reader_be16(r, cm->start_off + lo * 2u, &start_code) ||
                !reader_be16(r, cm->delta_off + lo * 2u, &delta_u) ||
                !reader_be16(r, cm->range_off + lo * 2u, &range_off)) {
                return 0;
            }
            if (cp >= start_code) {
                if (range_off == 0) {
                    gid = (cp + (uint32_t)delta_u) & 0xFFFFu;
                } else {
                    uint32_t addr = cm->range_off + lo * 2u + range_off + (cp - start_code) * 2u;
                    uint16_t raw = 0;
                    if (addr + 2u <= cm->sub_end && reader_be16(r, addr, &raw) && raw != 0) {
                        gid = ((uint32_t)raw + (uint32_t)delta_u) & 0xFFFFu;
                    }
                }
            }
        }
    } else if (cm->format == 6) {
        if (cp >= cm->first_code && cp < (uint32_t)cm->first_code + cm->entry_count) {
            uint16_t raw = 0;
            if (reader_be16(r, cm->sub_off + 10u + (cp - cm->first_code) * 2u, &raw)) {
                gid = raw;
            }
        }
    } else if (cm->format == 0) {
        if (cp < 256u) {
            uint8_t raw = 0;
            if (reader_read_at(r, cm->sub_off + 6u + cp, &raw, 1)) gid = raw;
        }
    }
    return gid < num_glyphs ? (uint16_t)gid : 0;
}

/* ---- 精简子集 SFNT 抽字与光栅化 / Minimal subset SFNT builder ---- */
typedef struct {
    uint16_t orig_gid;
    uint32_t arena_off;
    uint32_t blob_len;
    uint16_t advance;
    int16_t lsb;
} subset_glyph_t;

static uint16_t subset_intern_glyph(subset_glyph_t *glyphs, size_t *count,
                                    uint16_t orig_gid, uint16_t num_glyphs) {
    if (orig_gid == 0 || orig_gid >= num_glyphs) return 0;
    for (size_t i = 0; i < *count; ++i) {
        if (glyphs[i].orig_gid == orig_gid) return (uint16_t)(i + 1u);
    }
    if (*count >= PREVIEW_MAX_GLYPHS) return 0;
    size_t idx = (*count)++;
    glyphs[idx] = (subset_glyph_t){.orig_gid = orig_gid};
    return (uint16_t)(idx + 1u);
}

static bool read_loca_range(preview_reader_t *r, uint32_t loca_off, uint32_t loca_len,
                            bool loca_long, uint16_t orig_gid, uint32_t glyf_len,
                            uint32_t *out_off, uint32_t *out_len) {
    uint32_t a = 0, b = 0;
    if (loca_long) {
        uint32_t pos = (uint32_t)orig_gid * 4u;
        if (pos + 8u > loca_len) return false;
        uint8_t buf[8];
        if (!reader_read_at(r, loca_off + pos, buf, sizeof(buf))) return false;
        a = be32(buf);
        b = be32(buf + 4);
    } else {
        uint32_t pos = (uint32_t)orig_gid * 2u;
        if (pos + 4u > loca_len) return false;
        uint8_t buf[4];
        if (!reader_read_at(r, loca_off + pos, buf, sizeof(buf))) return false;
        a = (uint32_t)be16(buf) * 2u;
        b = (uint32_t)be16(buf + 2) * 2u;
    }
    if (b < a || b > glyf_len) return false;
    *out_off = a;
    *out_len = b - a;
    return true;
}

static bool rewrite_composite_children(uint8_t *blob, uint32_t blob_len,
                                       subset_glyph_t *glyphs, size_t *count,
                                       uint16_t num_glyphs) {
    if (blob_len < 10u || (int16_t)be16(blob) >= 0) return true;
    size_t p = 10u;
    while (p + 4u <= blob_len) {
        uint16_t flags = be16(blob + p);
        uint16_t orig_child = be16(blob + p + 2u);
        uint16_t mapped = subset_intern_glyph(glyphs, count, orig_child, num_glyphs);
        if (orig_child != 0 && mapped == 0) return false;
        put_be16(blob + p + 2u, mapped);
        p += 4u;
        if (flags & 0x0001u) {
            if (p + 4u > blob_len) break;
            p += 4u;
        } else {
            if (p + 2u > blob_len) break;
            p += 2u;
        }
        if (flags & 0x0008u) p += 2u;
        else if (flags & 0x0040u) p += 4u;
        else if (flags & 0x0080u) p += 8u;
        if ((flags & 0x0020u) == 0) break;
    }
    return true;
}

static bool build_and_raster_preview(const char *path, const char *label,
                                     int max_px, int max_width, int max_height,
                                     uint8_t **out_pixels, uint16_t *out_w, uint16_t *out_h) {
    if (!path || !path[0] || !label || !label[0] || ttf_font_path_is_builtin(path)) return false;

    int fd = open(path, O_RDONLY);
    if (fd < 0) return false;
    off_t end = lseek(fd, 0, SEEK_END);
    if (end < 64 || end > INT32_MAX) {
        close(fd);
        return false;
    }

    uint8_t *win = heap_caps_malloc(PREVIEW_WIN_SIZE * PREVIEW_WIN_SLOTS,
                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!win) {
        close(fd);
        return false;
    }

    preview_reader_t reader = {
        .fd = fd,
        .file_size = (uint32_t)end,
        .file_pos = (uint32_t)end,
        .win = win,
    };

    bool ok = false;
    uint8_t *glyf_arena = NULL;
    uint8_t *sfnt = NULL;

    do {
        uint8_t sfnt_hdr[12];
        if (!reader_read_at(&reader, 0, sfnt_hdr, sizeof(sfnt_hdr))) break;
        if (memcmp(sfnt_hdr, "ttcf", 4) == 0 || memcmp(sfnt_hdr, "OTTO", 4) == 0) break;
        uint16_t num_tables = be16(sfnt_hdr + 4);
        if (num_tables == 0 || num_tables > PREVIEW_MAX_TABLES) break;

        uint32_t off_cmap = 0, len_cmap = 0;
        uint32_t off_glyf = 0, len_glyf = 0;
        uint32_t off_head = 0, len_head = 0;
        uint32_t off_hhea = 0, len_hhea = 0;
        uint32_t off_hmtx = 0, len_hmtx = 0;
        uint32_t off_loca = 0, len_loca = 0;
        uint32_t off_maxp = 0, len_maxp = 0;

        for (uint16_t i = 0; i < num_tables; ++i) {
            uint8_t rec[16];
            if (!reader_read_at(&reader, 12u + (uint32_t)i * 16u, rec, sizeof(rec))) {
                off_head = 0;
                break;
            }
            uint32_t toff = be32(rec + 8);
            uint32_t tlen = be32(rec + 12);
            if (memcmp(rec, "cmap", 4) == 0) { off_cmap = toff; len_cmap = tlen; }
            else if (memcmp(rec, "glyf", 4) == 0) { off_glyf = toff; len_glyf = tlen; }
            else if (memcmp(rec, "head", 4) == 0) { off_head = toff; len_head = tlen; }
            else if (memcmp(rec, "hhea", 4) == 0) { off_hhea = toff; len_hhea = tlen; }
            else if (memcmp(rec, "hmtx", 4) == 0) { off_hmtx = toff; len_hmtx = tlen; }
            else if (memcmp(rec, "loca", 4) == 0) { off_loca = toff; len_loca = tlen; }
            else if (memcmp(rec, "maxp", 4) == 0) { off_maxp = toff; len_maxp = tlen; }
        }
        if (len_head < 54u || len_hhea < 36u || len_maxp < 6u ||
            len_cmap < 12u || len_hmtx < 4u || len_loca < 4u || len_glyf == 0) {
            break;
        }

        uint8_t head[54], hhea[36], maxp[6];
        if (!reader_read_at(&reader, off_head, head, sizeof(head)) ||
            !reader_read_at(&reader, off_hhea, hhea, sizeof(hhea)) ||
            !reader_read_at(&reader, off_maxp, maxp, sizeof(maxp))) {
            break;
        }
        const bool loca_long = be16(head + 50) != 0;
        const uint16_t num_hmetrics = be16(hhea + 34);
        const uint16_t num_glyphs = be16(maxp + 4);
        if (num_hmetrics == 0 || num_glyphs == 0) break;

        preview_cmap_t cmap;
        if (!preview_cmap_init(&reader, off_cmap, len_cmap, &cmap)) break;

        uint32_t cps[PREVIEW_MAX_CHARS];
        uint16_t char_gids[PREVIEW_MAX_CHARS];
        size_t char_count = 0;
        const char *cursor = label;
        while (*cursor && char_count < PREVIEW_MAX_CHARS) {
            cps[char_count++] = decode_utf8(&cursor);
        }
        if (char_count == 0) break;

        subset_glyph_t glyphs[PREVIEW_MAX_GLYPHS];
        size_t glyph_count = 0;
        size_t mapped_visible = 0;
        for (size_t i = 0; i < char_count; ++i) {
            uint16_t orig = 0;
            bool cached_cp = false;
            for (size_t prev = 0; prev < i; ++prev) {
                if (cps[prev] == cps[i]) {
                    char_gids[i] = char_gids[prev];
                    cached_cp = true;
                    break;
                }
            }
            if (cached_cp) {
                if (char_gids[i] != 0) ++mapped_visible;
                continue;
            }
            orig = preview_cmap_lookup(&reader, &cmap, cps[i], num_glyphs);
            char_gids[i] = subset_intern_glyph(glyphs, &glyph_count, orig, num_glyphs);
            if (char_gids[i] != 0) ++mapped_visible;
        }
        // 目标字库连标签里的字都不覆盖时回退界面字体，避免画成空白卡片。
        // Fall back to UI text when the font maps none of the label's characters.
        if (mapped_visible == 0 || glyph_count == 0) break;

        glyf_arena = heap_caps_malloc(PREVIEW_GLYF_ARENA_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!glyf_arena) break;

        uint32_t arena_used = 0;
        bool read_ok = true;
        for (size_t i = 0; i < glyph_count; ++i) {
            uint32_t goff = 0, glen = 0;
            if (!read_loca_range(&reader, off_loca, len_loca, loca_long,
                                 glyphs[i].orig_gid, len_glyf, &goff, &glen)) {
                read_ok = false;
                break;
            }
            if (glen > PREVIEW_MAX_SINGLE_GLYF) {
                read_ok = false;
                break;
            }
            uint32_t padded = align4(glen);
            if (arena_used + padded > PREVIEW_GLYF_ARENA_MAX) {
                read_ok = false;
                break;
            }
            glyphs[i].arena_off = arena_used;
            glyphs[i].blob_len = glen;
            if (glen > 0) {
                uint8_t *dst = glyf_arena + arena_used;
                if (!reader_read_at(&reader, off_glyf + goff, dst, glen)) {
                    read_ok = false;
                    break;
                }
                if (padded > glen) memset(dst + glen, 0, padded - glen);
                if (!rewrite_composite_children(dst, glen, glyphs, &glyph_count, num_glyphs)) {
                    read_ok = false;
                    break;
                }
                arena_used += padded;
            }
        }
        if (!read_ok) break;

        // 仅读取这几个字形的 hmtx 度量（每字 4 字节）。/ Fetch hmtx only for these glyphs (4 bytes each).
        for (size_t i = 0; i < glyph_count; ++i) {
            uint16_t orig = glyphs[i].orig_gid;
            if (orig < num_hmetrics) {
                uint32_t pos = (uint32_t)orig * 4u;
                uint8_t buf[4];
                if (pos + 4u > len_hmtx || !reader_read_at(&reader, off_hmtx + pos, buf, 4u)) {
                    read_ok = false;
                    break;
                }
                glyphs[i].advance = be16(buf);
                glyphs[i].lsb = (int16_t)be16(buf + 2);
            } else {
                uint32_t last_pos = (uint32_t)(num_hmetrics - 1u) * 4u;
                uint32_t lsb_pos = (uint32_t)num_hmetrics * 4u + (uint32_t)(orig - num_hmetrics) * 2u;
                uint16_t adv = 0, lsb_u = 0;
                if (last_pos + 2u > len_hmtx || !reader_be16(&reader, off_hmtx + last_pos, &adv)) {
                    read_ok = false;
                    break;
                }
                if (lsb_pos + 2u <= len_hmtx) (void)reader_be16(&reader, off_hmtx + lsb_pos, &lsb_u);
                glyphs[i].advance = adv;
                glyphs[i].lsb = (int16_t)lsb_u;
            }
        }
        if (!read_ok) break;

        // 拼装极小合成 SFNT：仅含这几个字形，体积通常 2–12 KiB。
        // Assemble a minimal synthetic SFNT containing only these glyphs (~2–12 KiB).
        const uint16_t total_glyphs = (uint16_t)(glyph_count + 1u);
        const uint32_t sz_cmap = 36u;
        const uint32_t sz_glyf = arena_used > 0 ? arena_used : 4u;
        const uint32_t sz_head = 54u;
        const uint32_t sz_hhea = 36u;
        const uint32_t sz_hmtx = (uint32_t)total_glyphs * 4u;
        const uint32_t sz_loca = ((uint32_t)total_glyphs + 1u) * 4u;
        const uint32_t sz_maxp = 6u;

        const char *tags[7] = {"cmap", "glyf", "head", "hhea", "hmtx", "loca", "maxp"};
        const uint32_t lengths[7] = {sz_cmap, sz_glyf, sz_head, sz_hhea, sz_hmtx, sz_loca, sz_maxp};
        uint32_t offsets[7];
        uint32_t total = 12u + 7u * 16u;
        for (int i = 0; i < 7; ++i) {
            offsets[i] = total;
            total = align4(total + lengths[i]);
        }

        sfnt = heap_caps_calloc(1, total, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!sfnt) break;

        put_be32(sfnt, 0x00010000u);
        put_be16(sfnt + 4, 7u);
        put_be16(sfnt + 6, 64u);
        put_be16(sfnt + 8, 2u);
        put_be16(sfnt + 10, 32u);
        for (int i = 0; i < 7; ++i) {
            uint8_t *rec = sfnt + 12u + (size_t)i * 16u;
            memcpy(rec, tags[i], 4);
            put_be32(rec + 8, offsets[i]);
            put_be32(rec + 12, lengths[i]);
        }

        // 最小合法 Format 4 cmap，使 stbtt_InitFont 通过校验。/ Minimal valid Format 4 cmap for stbtt_InitFont.
        uint8_t *dst_cmap = sfnt + offsets[0];
        put_be16(dst_cmap + 2, 1u);
        put_be16(dst_cmap + 4, 3u);
        put_be16(dst_cmap + 6, 1u);
        put_be32(dst_cmap + 8, 12u);
        put_be16(dst_cmap + 12, 4u);
        put_be16(dst_cmap + 14, 24u);
        put_be16(dst_cmap + 18, 2u);
        put_be16(dst_cmap + 20, 2u);
        put_be16(dst_cmap + 26, 0xFFFFu);
        put_be16(dst_cmap + 30, 0xFFFFu);
        put_be16(dst_cmap + 32, 1u);

        if (arena_used > 0) memcpy(sfnt + offsets[1], glyf_arena, arena_used);

        memcpy(sfnt + offsets[2], head, sizeof(head));
        put_be16(sfnt + offsets[2] + 50, 1u); // long loca

        memcpy(sfnt + offsets[3], hhea, sizeof(hhea));
        put_be16(sfnt + offsets[3] + 34, total_glyphs);

        uint8_t *dst_hmtx = sfnt + offsets[4];
        for (size_t i = 0; i < glyph_count; ++i) {
            uint8_t *e = dst_hmtx + (i + 1u) * 4u;
            put_be16(e, glyphs[i].advance);
            put_be16(e + 2, (uint16_t)glyphs[i].lsb);
        }

        uint8_t *dst_loca = sfnt + offsets[5];
        put_be32(dst_loca, 0u);
        put_be32(dst_loca + 4, 0u);
        for (size_t i = 0; i < glyph_count; ++i) {
            uint32_t end_off = glyphs[i].arena_off + align4(glyphs[i].blob_len);
            put_be32(dst_loca + (i + 1u) * 4u, glyphs[i].arena_off);
            put_be32(dst_loca + (i + 2u) * 4u, end_off);
        }

        uint8_t *dst_maxp = sfnt + offsets[6];
        put_be32(dst_maxp, 0x00010000u);
        put_be16(dst_maxp + 4, total_glyphs);

        heap_caps_free(glyf_arena);
        glyf_arena = NULL;
        heap_caps_free(win);
        win = NULL;
        close(fd);
        fd = -1;

        ok = ttf_font_raster_subset_preview(sfnt, char_gids, char_count,
                                            max_px, max_width, max_height,
                                            out_pixels, out_w, out_h);
    } while (0);

    heap_caps_free(sfnt);
    heap_caps_free(glyf_arena);
    heap_caps_free(win);
    if (fd >= 0) close(fd);
    return ok;
}

/* ---- 有界 PSRAM LRU 预览缓存 / Bounded PSRAM LRU preview cache ---- */
typedef struct preview_entry {
    uint64_t hash;
    char path[TTF_FONT_PATH_MAX];
    char label[TTF_FONT_NAME_MAX];
    int16_t max_px;
    int16_t max_width;
    int16_t max_height;
    uint16_t width;
    uint16_t height;
    bool ok;
    uint8_t *pixels;
    size_t pixel_bytes;
    struct preview_entry *prev;
    struct preview_entry *next;
} preview_entry_t;

static preview_entry_t *s_head;
static preview_entry_t *s_tail;
static size_t s_entry_count;
static size_t s_total_bytes;

static uint64_t fnv1a_bytes(uint64_t h, const void *data, size_t n) {
    const uint8_t *p = data;
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static uint64_t preview_key_hash(const char *path, const char *label,
                                 int max_px, int max_width, int max_height) {
    uint64_t h = 14695981039346656037ULL;
    h = fnv1a_bytes(h, path, strlen(path));
    h = fnv1a_bytes(h, "\0", 1);
    h = fnv1a_bytes(h, label, strlen(label));
    int dims[3] = {max_px, max_width, max_height};
    return fnv1a_bytes(h, dims, sizeof(dims));
}

static void lru_detach(preview_entry_t *e) {
    if (e->prev) e->prev->next = e->next;
    else if (s_head == e) s_head = e->next;
    if (e->next) e->next->prev = e->prev;
    else if (s_tail == e) s_tail = e->prev;
    e->prev = e->next = NULL;
}

static void lru_push_front(preview_entry_t *e) {
    e->prev = NULL;
    e->next = s_head;
    if (s_head) s_head->prev = e;
    s_head = e;
    if (!s_tail) s_tail = e;
}

static void lru_evict_tail(void) {
    preview_entry_t *victim = s_tail;
    if (!victim) return;
    lru_detach(victim);
    s_total_bytes -= sizeof(*victim) + victim->pixel_bytes;
    --s_entry_count;
    heap_caps_free(victim->pixels);
    heap_caps_free(victim);
}

static preview_entry_t *cache_find(const char *path, const char *label,
                                   int max_px, int max_width, int max_height) {
    uint64_t hash = preview_key_hash(path, label, max_px, max_width, max_height);
    for (preview_entry_t *e = s_head; e; e = e->next) {
        if (e->hash == hash && e->max_px == max_px &&
            e->max_width == max_width && e->max_height == max_height &&
            strcmp(e->path, path) == 0 && strcmp(e->label, label) == 0) {
            if (e != s_head) {
                lru_detach(e);
                lru_push_front(e);
            }
            return e;
        }
    }
    return NULL;
}

bool ttf_font_preview_prepare(const char *path, const char *label,
                              int max_px, int max_width, int max_height) {
    if (!path || !path[0] || !label || !label[0] ||
        max_px <= 0 || max_width <= 0 || max_height <= 0) {
        return false;
    }
    preview_entry_t *hit = cache_find(path, label, max_px, max_width, max_height);
    if (hit) return hit->ok && hit->pixels != NULL;

    uint8_t *pixels = NULL;
    uint16_t w = 0, h = 0;
    bool ok = build_and_raster_preview(path, label, max_px, max_width, max_height, &pixels, &w, &h);
    size_t pixel_bytes = ok && pixels ? ((size_t)w + 1u) / 2u * (size_t)h : 0u;
    size_t need = sizeof(preview_entry_t) + pixel_bytes;

    while (s_tail && (s_entry_count >= PREVIEW_CACHE_MAX_ENTRIES ||
                      s_total_bytes + need > PREVIEW_CACHE_LIMIT)) {
        lru_evict_tail();
    }
    if (s_total_bytes + need > PREVIEW_CACHE_LIMIT) {
        heap_caps_free(pixels);
        return false;
    }

    preview_entry_t *entry = heap_caps_calloc(1, sizeof(*entry), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!entry) {
        heap_caps_free(pixels);
        return false;
    }
    entry->hash = preview_key_hash(path, label, max_px, max_width, max_height);
    strlcpy(entry->path, path, sizeof(entry->path));
    strlcpy(entry->label, label, sizeof(entry->label));
    entry->max_px = (int16_t)max_px;
    entry->max_width = (int16_t)max_width;
    entry->max_height = (int16_t)max_height;
    entry->width = w;
    entry->height = h;
    entry->ok = ok && pixels != NULL;
    entry->pixels = entry->ok ? pixels : NULL;
    entry->pixel_bytes = entry->ok ? pixel_bytes : 0u;
    if (!entry->ok) heap_caps_free(pixels);

    lru_push_front(entry);
    ++s_entry_count;
    s_total_bytes += sizeof(*entry) + entry->pixel_bytes;
    return entry->ok;
}

bool ttf_font_preview_draw_cached(uint8_t *fb, int cx, int cy,
                                  const char *path, const char *label,
                                  int max_px, int max_width, int max_height) {
    if (!fb || !path || !path[0] || !label || !label[0]) return false;
    preview_entry_t *entry = cache_find(path, label, max_px, max_width, max_height);
    if (!entry || !entry->ok || !entry->pixels || entry->width == 0 || entry->height == 0) {
        return false;
    }
    const int left = cx - (int)entry->width / 2;
    const int top = cy - (int)entry->height / 2;
    const size_t stride = ((size_t)entry->width + 1u) / 2u;
    for (int y = 0; y < (int)entry->height; ++y) {
        const uint8_t *row = entry->pixels + (size_t)y * stride;
        const int py = top + y;
        for (int x = 0; x < (int)entry->width; ++x) {
            uint8_t cell = row[x >> 1];
            uint8_t dark = (x & 1) ? (cell & 0x0Fu) : (cell >> 4);
            if (dark == 0) continue;
            uint8_t gray = (uint8_t)((15u - dark) << 4);
            epd_draw_pixel(left + x, py, gray, fb);
        }
    }
    return true;
}

size_t ttf_font_preview_cache_clear(void) {
    size_t freed = s_total_bytes;
    while (s_tail) lru_evict_tail();
    return freed;
}

void ttf_font_preview_visit_allocations(void (*visit)(void *context, const void *allocation),
                                        void *context) {
    if (!visit) return;
    for (const preview_entry_t *e = s_head; e; e = e->next) {
        visit(context, e);
        visit(context, e->pixels);
    }
}
