#!/usr/bin/env python3
"""逐块比对固件绘制输入，覆盖重入与损坏回退。/ Compare every decoder input and exercise contention and corrupt blocks."""

import struct
import subprocess
import tempfile
from pathlib import Path

from pack_ui_art import read_blocks
from run_reader_baseline import toolchain
from ui_art_test_support import ROOT, art_fixture

UNIT = r'''
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "ui_packed_art.c"

static FILE *reference;
static unsigned calls;
static bool compare(const uint8_t *data, size_t bytes, void *ctx) {
    (void)ctx;
    int lo = fgetc(reference), hi = fgetc(reference);
    assert(lo >= 0 && hi >= 0 && bytes == (size_t)(lo + (hi << 8)));
    for (size_t i = 0; i < bytes; ++i) assert(data[i] == fgetc(reference));
    ++calls;
    return true;
}
static bool unexpected(const uint8_t *data, size_t bytes, void *ctx) {
    (void)data; (void)bytes; (void)ctx;
    assert(0);
    return false;
}
static void *compete(void *ctx) {
    assert(!ui_packed_art_paint(UI_ART_SETUP, 0, unexpected, ctx));
    return NULL;
}
static bool nested(const uint8_t *data, size_t bytes, void *ctx) {
    assert(bytes && data);
    uint8_t saved[ART_BUFFER_SIZE];
    memcpy(saved, data, bytes);
    assert(!ui_packed_art_paint(UI_ART_CLOCK, 0, unexpected, ctx));
    pthread_t other;
    assert(!pthread_create(&other, NULL, compete, ctx));
    assert(!pthread_join(other, NULL));
    assert(!memcmp(saved, data, bytes));
    return false;
}
int main(int argc, char **argv) {
    assert(argc == 2);
    reference = fopen(argv[1], "rb");
    assert(reference);
    assert(!ui_packed_art_paint(UI_ART_NAV, 32, unexpected, NULL));
    assert(!ui_packed_art_paint(UI_ART_SETUP, 3, unexpected, NULL));
    assert(!ui_packed_art_paint(UI_ART_CLOCK, 21, unexpected, NULL));
    assert(!ui_packed_art_paint((ui_art_kind_t)-1, 0, unexpected, NULL));
    assert(!ui_packed_art_paint(UI_ART_NAV, 0, NULL, NULL));
    assert(!ui_packed_art_paint(UI_ART_NAV, 0, nested, NULL));
    art_block_t original = art_blocks[0];
    for (int fault = 0; fault < 7; ++fault) {
        art_blocks[0] = original;
        switch (fault) {
            case 0: art_blocks[0].offset = UINT32_MAX; break;
            case 1: art_blocks[0].raw = ART_BUFFER_SIZE + 1; break;
            case 2: art_blocks[0].packed--; break;
            case 3: art_blocks[0].packed++; break;
            case 4: art_blocks[0].raw--; break;
            case 5: art_blocks[0].raw++; break;
            case 6: art_payload[original.packed-1] ^= 1; break;
        }
        assert(!ui_packed_art_paint(UI_ART_CLOCK, 0, unexpected, NULL));
    }
    art_payload[original.packed-1] ^= 1;
    art_blocks[0] = original;
    const unsigned counts[] = {21, 3, 32};
    for (int group = 0; group < 3; ++group)
        for (unsigned i = 0; i < counts[group]; ++i)
            assert(ui_packed_art_paint((ui_art_kind_t)group, i, compare, NULL));
    assert(calls == 56 && fgetc(reference) == EOF && !ferror(reference));
    assert(!fclose(reference));
    puts("PASS: 56 original run streams, invalid indexes, truncation, extra bytes, checksum, nesting, contention and recovery");
}
'''

with tempfile.TemporaryDirectory(prefix="ui-art-") as name:
    work = Path(name)
    env, compiler = toolchain(work)
    directory = art_fixture(work)
    header = directory / "ui_art_data.inc"
    # 仅测试副本允许故障注入。/ Enable fault injection only in the test copy.
    header.write_text(header.read_text().replace("static const art_block_t", "static art_block_t")
                     .replace("static const uint8_t art_payload", "static uint8_t art_payload"))
    blocks = read_blocks(ROOT / "main/assets")
    reference = work / "runs.bin"
    reference.write_bytes(b"".join(struct.pack("<H", len(block)) + block
                                   for group in ("CLOCK", "SETUP", "NAV") for block in blocks[group]))
    (work / "test.c").write_text(UNIT)
    subprocess.run(compiler + ["-std=gnu11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                              "-I" + str(directory), str(work / "test.c"), "-pthread", "-lz",
                              "-o", str(work / "test")], env=env, check=True)
    subprocess.run([str(work / "test"), str(reference)], env=env, check=True)
