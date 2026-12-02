/* SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 运行真实 ZIP 解析与边界校验，inflate 在主机适配到 zlib。
 * Run real ZIP parsing and boundary checks, adapting host inflate to zlib.
 * 冻结：只读取 ZIP 夹具，恢复缓存仅写入独立的临时测试文件。
 * Frozen: Read ZIP fixtures only; write recovery caches only to a separate temporary test file.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zip_reader.h"

typedef struct {
    const char* path;
    bool called;
} cache_fixture_t;

static FILE* fixture_cache_open(void* ctx) {
    cache_fixture_t* fixture = ctx;
    assert(!fixture->called);
    fixture->called = true;
    return fopen(fixture->path, "rb");
}

int main(int argc, char** argv) {
    assert(argc >= 3);
    zip_reader_t* zip = NULL;
    const char* mode = argv[1];
    bool recovery = !strncmp(mode, "recover-", 8);
    bool normal_epub = !strncmp(mode, "epub-", 5);
    zip_epub_open_mode_t opened = ZIP_EPUB_STRICT;
    zip_epub_open_mode_t expect = recovery ? ZIP_EPUB_REBUILT : ZIP_EPUB_STRICT;
    bool write_cache = false;
    bool expect_callback = false;
    cache_fixture_t cache = {0};
    if (recovery) mode += 8;
    if (normal_epub) mode += 5;
    if (!strncmp(mode, "cache-", 6)) {
        assert(argc >= 5);
        cache.path = argv[--argc];
        mode += 6;
        if (!strncmp(mode, "write-", 6)) { expect = ZIP_EPUB_REBUILT; write_cache = true; mode += 6; }
        else if (!strncmp(mode, "use-", 4)) { expect = ZIP_EPUB_CACHED; expect_callback = true; mode += 4; }
        else if (!strncmp(mode, "miss-", 5)) { expect = ZIP_EPUB_REBUILT; expect_callback = true; mode += 5; }
        else { assert(!strncmp(mode, "ignore-", 7)); mode += 7; }
    }
    esp_err_t err = recovery || normal_epub || cache.path ?
        zip_open_epub(argv[2], &zip, &opened, cache.path && !write_cache ? fixture_cache_open : NULL, &cache) :
        zip_open(argv[2], &zip);
    assert(cache.called == expect_callback);
    if (!strcmp(mode, "reject-open")) {
        assert(err != ESP_OK && zip == NULL && opened == ZIP_EPUB_STRICT);
        return 0;
    }
    assert(err == ESP_OK && zip && opened == expect);
    if (write_cache) {
        FILE* file = fopen(cache.path, "wb");
        assert(file && zip_write_epub_recovery_cache(zip, file) && fclose(file) == 0);
    }
    assert(zip_find(zip, "not-present") == -1);
    assert(zip_find(NULL, "x") == -1);
    assert(zip_entry_size(zip, -1) == 0);
    if (!strcmp(mode, "empty")) { zip_close(zip); return 0; }
    assert(argc >= 4);
    int index = zip_find(zip, argv[3]);
    assert(index >= 0);
    size_t size = zip_entry_size(zip, index);
    if (!strcmp(mode, "reject-prefix")) {
        unsigned char byte = 0xcc;
        assert(zip_extract_prefix(zip, index, &byte, 1) != ESP_OK && byte == 0xcc);
        zip_close(zip);
        return 0;
    }
    if (!strcmp(mode, "prefix")) {
        unsigned char bounded[257 + 16];
        memset(bounded, 0xcc, sizeof(bounded));
        const size_t written = size < 257 ? size : 257;
        assert(zip_extract_prefix(zip, index, bounded, 257) == ESP_OK);
        assert(argc == 5);
        FILE *expected = fopen(argv[4], "rb");
        assert(expected);
        for (size_t i = 0; i < written; ++i) assert(fgetc(expected) == bounded[i]);
        for (size_t i = written; i < sizeof(bounded); ++i) assert(bounded[i] == 0xcc);
        fclose(expected);
        zip_close(zip);
        return 0;
    }
    unsigned char* out = malloc(size ? size : 1);
    assert(out);
    if (size) assert(zip_extract(zip, index, out, size - 1) != ESP_OK);
    err = zip_extract(zip, index, out, size);
    if (!strcmp(mode, "reject-extract")) assert(err != ESP_OK);
    else {
        assert(err == ESP_OK && argc == 5);
        FILE* expected = fopen(argv[4], "rb");
        assert(expected);
        for (size_t i = 0; i < size; ++i) assert(fgetc(expected) == out[i]);
        assert(fgetc(expected) == EOF);
        fclose(expected);
        if (!size) assert(zip_extract(zip, index, NULL, 0) == ESP_OK);
    }
    free(out);
    zip_close(zip);
    zip_close(NULL);
}
