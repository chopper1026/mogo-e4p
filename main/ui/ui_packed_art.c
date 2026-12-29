/*
 * 中文：共享外部静态缓冲，避免绘制时申请堆内存或将 ROM 解压器放在任务栈上。
 * English: Share static PSRAM to avoid heap allocations and large inflater frames while painting.
 */
#include "ui_packed_art.h"
#include "esp_attr.h"
#include "miniz.h"
#include <stdatomic.h>

typedef struct { uint16_t first, count; } art_range_t;
typedef struct { uint32_t offset; uint16_t packed, raw; } art_block_t;
#include "ui_art_data.inc"

static EXT_RAM_BSS_ATTR tinfl_decompressor s_inflater;
static EXT_RAM_BSS_ATTR uint8_t s_runs[ART_BUFFER_SIZE];
static atomic_flag s_busy = ATOMIC_FLAG_INIT;

bool ui_packed_art_paint(ui_art_kind_t kind, unsigned index, ui_art_paint_fn paint, void *ctx) {
    if (!paint || (unsigned)kind >= sizeof(art_ranges) / sizeof(art_ranges[0])) return false;
    const art_range_t *range = &art_ranges[kind];
    if (index >= range->count || range->first + index >= sizeof(art_blocks) / sizeof(art_blocks[0])) return false;
    const art_block_t *block = &art_blocks[range->first + index];
    if (!block->raw || block->raw > sizeof(s_runs) || !block->packed ||
        block->offset > sizeof(art_payload) || block->packed > sizeof(art_payload) - block->offset) return false;

    // 保护解压和消费全过程。重入立即返回，不阻塞绘制线程。
    // Hold ownership through the callback. Nested or concurrent requests never block the UI.
    if (atomic_flag_test_and_set_explicit(&s_busy, memory_order_acquire)) return false;
    tinfl_init(&s_inflater);
    size_t input = block->packed, output = block->raw;
    tinfl_status status = tinfl_decompress(&s_inflater, art_payload + block->offset, &input,
        s_runs, s_runs, &output, TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    bool ok = status == TINFL_STATUS_DONE && input == block->packed && output == block->raw &&
              paint(s_runs, output, ctx);
    atomic_flag_clear_explicit(&s_busy, memory_order_release);
    return ok;
}
