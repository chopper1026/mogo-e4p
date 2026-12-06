#!/usr/bin/env python3
"""Validate read-only compatibility with legacy stable shelf data."""
from pathlib import Path
import shutil, subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CACHE_SOURCE = (ROOT / "main/book/book_shelf_cache.c").read_text(encoding="utf-8")

with tempfile.TemporaryDirectory(prefix="book-shelf-cache-") as directory:
    root = Path(directory)
    cache_dir = root / "cache"
    cache_dir.mkdir()
    cache_dir_c = str(cache_dir).replace('\\', '\\\\').replace('"', '\\"')
    source = root / "test.c"
    source.write_text(f'''#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define BOOK_SHELF_CACHE_DIR "{cache_dir_c}"
#include "{ROOT / 'main/book/book_shelf_scan.h'}"
static void *heap_caps_calloc(size_t count, size_t size, int caps) {{ (void)caps; return calloc(count, size); }}
static unsigned cache_writes;
static FILE *count_cache_writes(const char *path, const char *mode) {{
    if (!strcmp(mode, "wb")) ++cache_writes;
    return fopen(path, mode);
}}
#define fopen count_cache_writes
{CACHE_SOURCE}
#undef fopen

static void write_fixture(const char *path, book_shelf_cache_record_t record, bool corrupt) {{
    uint64_t checksum = UINT64_C(1469598103934665603);
    for (size_t i = 0; i < sizeof(record); ++i)
        checksum = (checksum ^ ((const unsigned char *)&record)[i]) * UINT64_C(1099511628211);
    book_shelf_cache_header_t header = {{.magic=0x53434631, .version=2, .record_size=sizeof(record),
        .count=1, .checksum=checksum + corrupt}};
    FILE *file = fopen(path, "wb"); assert(file);
    assert(fwrite(&header,sizeof(header),1,file)==1 && fwrite(&record,sizeof(record),1,file)==1);
    assert(!fclose(file));
}}

int main(void) {{
    const char *path = "/sdcard/books/book.epub";
    const int64_t modified = INT64_C(1700000000);
    const char *cache_file = "{cache_dir_c}/.mogo-shelf-catalog-card_one.bin";
    book_shelf_cache_record_t row = {{.path="/sdcard/books/book.epub", .name="第一版", .author="作者",
        .size=1, .modified=modified}};
    write_fixture(cache_file,row,false);
    book_shelf_cache_t *cache = book_shelf_cache_open("card/one"); assert(cache);
    char name[256], author[128];
    assert(book_shelf_cache_lookup(cache,path,1,modified,name,sizeof(name),author,sizeof(author)));
    assert(!strcmp(name,"第一版") && !strcmp(author,"作者"));
    assert(!book_shelf_cache_lookup(cache,path,2,modified,NULL,0,NULL,0));
    assert(!book_shelf_cache_lookup(cache,path,1,modified+2,NULL,0,NULL,0));
    assert(!book_shelf_cache_lookup(cache,"/sdcard/books/other.epub",1,modified,NULL,0,NULL,0));
    book_shelf_cache_close(cache);
    cache = book_shelf_cache_open("second-card"); assert(cache);
    assert(!book_shelf_cache_lookup(cache,path,1,modified,NULL,0,NULL,0));
    book_shelf_cache_close(cache);
    write_fixture(cache_file,row,true);
    cache = book_shelf_cache_open("card/one"); assert(cache);
    assert(!book_shelf_cache_lookup(cache,path,1,modified,NULL,0,NULL,0));
    book_shelf_cache_close(cache);
    memset(row.name,'x',sizeof(row.name));
    write_fixture(cache_file,row,false);
    cache = book_shelf_cache_open("card/one"); assert(cache);
    assert(!book_shelf_cache_lookup(cache,path,1,modified,NULL,0,NULL,0));
    book_shelf_cache_close(cache);
    assert(cache_writes==0); unlink(cache_file);
    puts("book_shelf_cache: PASS (legacy keying, card isolation, checksum, no writes)"); return 0;
}}
''', encoding="utf-8")
    heap_header = root / "esp_heap_caps.h"
    heap_header.write_text("#pragma once\n#include <stddef.h>\n#define MALLOC_CAP_SPIRAM 1\n#define MALLOC_CAP_8BIT 2\nvoid *heap_caps_calloc(size_t,size_t,int);\n", encoding="utf-8")
    (root / "nvs.h").write_text("#pragma once\n#include <stdint.h>\ntypedef int nvs_handle_t;\n", encoding="utf-8")
    binary = root / "test"
    subprocess.run([shutil.which("cc") or "cc", "-std=c11", "-D_DEFAULT_SOURCE", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-I" + str(root), "-I" + str(ROOT / "main/book"), "-I" + str(ROOT / "main"),
                    str(source), "-o", str(binary)], cwd=ROOT, check=True)
    subprocess.run([str(binary)], cwd=ROOT, check=True)
