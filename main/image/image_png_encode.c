/*
 * 中文：使用 zlib 分片流式写入标准 4-bit 灰度 PNG，优先从 PSRAM 申请压缩状态以保护内部 RAM。
 * English: Stream standard 4-bit grayscale PNG chunks via zlib, preferring PSRAM for deflate state to preserve internal RAM.
 */
#include "image_png_encode.h"

#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

#define PNG_IDAT_BUF_SIZE 16384u

static void *png_alloc(size_t bytes) {
    if (!bytes) return NULL;
#ifdef ESP_PLATFORM
    void *ptr = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!ptr) ptr = malloc(bytes);
    return ptr;
#else
    return malloc(bytes);
#endif
}

static void png_free(void *ptr) {
    free(ptr);
}

static voidpf png_zalloc(voidpf opaque, uInt items, uInt size) {
    (void)opaque;
    if (!items || !size) return Z_NULL;
    const size_t total = (size_t)items * (size_t)size;
    if (total / items != size) return Z_NULL;
    void *ptr = png_alloc(total);
    if (!ptr) return Z_NULL;
    memset(ptr, 0, total);
    return ptr;
}

static void png_zfree(voidpf opaque, voidpf address) {
    (void)opaque;
    png_free(address);
}

static void put_be32(uint8_t out[4], uint32_t value) {
    out[0] = (uint8_t)(value >> 24);
    out[1] = (uint8_t)(value >> 16);
    out[2] = (uint8_t)(value >> 8);
    out[3] = (uint8_t)value;
}

static bool write_chunk(FILE *out, const char type[4], const uint8_t *data, uint32_t length) {
    uint8_t header[8];
    put_be32(header, length);
    memcpy(header + 4, type, 4);
    if (fwrite(header, 1, sizeof(header), out) != sizeof(header)) return false;
    if (length && fwrite(data, 1, length, out) != length) return false;
    uLong crc = crc32(0L, Z_NULL, 0);
    crc = crc32(crc, (const Bytef *)type, 4);
    if (length) crc = crc32(crc, (const Bytef *)data, length);
    uint8_t tail[4];
    put_be32(tail, (uint32_t)crc);
    return fwrite(tail, 1, sizeof(tail), out) == sizeof(tail);
}

bool image_png_encode_4bpp(FILE *out, unsigned width, unsigned height,
                           image_png_read_row_fn read_row, void *context) {
    if (!out || !read_row || !width || !height || width > 0x7fffffffu || height > 0x7fffffffu)
        return false;

    static const uint8_t signature[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    if (fwrite(signature, 1, sizeof(signature), out) != sizeof(signature)) return false;

    uint8_t ihdr[13];
    put_be32(ihdr, (uint32_t)width);
    put_be32(ihdr + 4, (uint32_t)height);
    ihdr[8] = 4;  // 4-bit grayscale / 4位灰度
    ihdr[9] = 0;  // color type 0: grayscale / 灰度颜色类型
    ihdr[10] = 0; // deflate / 压缩方式
    ihdr[11] = 0; // adaptive filter / 滤波方式
    ihdr[12] = 0; // no interlace / 非隔行
    if (!write_chunk(out, "IHDR", ihdr, sizeof(ihdr))) return false;

    const size_t row_bytes = ((size_t)width + 1u) / 2u;
    const size_t scanline_bytes = row_bytes + 1u;
    uint8_t *scanline = png_alloc(scanline_bytes);
    uint8_t *idat_buf = png_alloc(PNG_IDAT_BUF_SIZE);
    if (!scanline || !idat_buf) {
        png_free(scanline);
        png_free(idat_buf);
        return false;
    }

    z_stream zs;
    memset(&zs, 0, sizeof(zs));
    zs.zalloc = png_zalloc;
    zs.zfree = png_zfree;
    // 4KB 滑动窗 + 速压档位：在约 20KB PSRAM 内快速压缩墨水屏文字与界面。
    // 4KB window at fast level compresses e-ink text and UI quickly within ~20KB of PSRAM.
    if (deflateInit2(&zs, Z_BEST_SPEED, Z_DEFLATED, 12, 4, Z_DEFAULT_STRATEGY) != Z_OK) {
        png_free(scanline);
        png_free(idat_buf);
        return false;
    }

    bool ok = true;
    zs.next_out = idat_buf;
    zs.avail_out = PNG_IDAT_BUF_SIZE;

    for (unsigned y = 0; y < height && ok; ++y) {
        scanline[0] = 0; // Filter type 0: None / 滤波类型 0：无
        if (!read_row(context, y, scanline + 1)) {
            ok = false;
            break;
        }
        if (width & 1u) scanline[row_bytes] &= 0xf0u;

        zs.next_in = scanline;
        zs.avail_in = (uInt)scanline_bytes;
        while (zs.avail_in > 0) {
            int ret = deflate(&zs, Z_NO_FLUSH);
            if (ret != Z_OK) {
                ok = false;
                break;
            }
            if (zs.avail_out == 0) {
                if (!write_chunk(out, "IDAT", idat_buf, PNG_IDAT_BUF_SIZE)) {
                    ok = false;
                    break;
                }
                zs.next_out = idat_buf;
                zs.avail_out = PNG_IDAT_BUF_SIZE;
            }
        }
    }

    while (ok) {
        int ret = deflate(&zs, Z_FINISH);
        if (ret != Z_OK && ret != Z_STREAM_END) {
            ok = false;
            break;
        }
        const uint32_t produced = (uint32_t)(PNG_IDAT_BUF_SIZE - zs.avail_out);
        if (produced && !write_chunk(out, "IDAT", idat_buf, produced)) {
            ok = false;
            break;
        }
        zs.next_out = idat_buf;
        zs.avail_out = PNG_IDAT_BUF_SIZE;
        if (ret == Z_STREAM_END) break;
    }

    (void)deflateEnd(&zs);
    png_free(scanline);
    png_free(idat_buf);

    if (ok) ok = write_chunk(out, "IEND", NULL, 0);
    return ok && !ferror(out);
}
