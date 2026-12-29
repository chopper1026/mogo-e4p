#!/usr/bin/env python3
"""Inject every allocation failure into the production directory JSON response."""
from pathlib import Path
import subprocess
import tempfile

from run_reader_baseline import toolchain
from home_cover_cache_host_test import function

ROOT = Path(__file__).resolve().parents[1]


def main():
    receiver = ROOT / "components/wifi_transfer/wifi_transfer.c"
    production = receiver.read_text()
    stage_prefix = production[production.index("#define TRANSFER_MEDIA_NAME_MAX "):
                              production.index("static size_t book_upload_name_limit(")]
    stage_check = production[production.index("static bool book_staging_name("):
                             production.index("/* ---- 请求与存储")]
    send_json = production[production.index("static esp_err_t send_json("):
                           production.index("static esp_err_t file_response(")]
    listing = production[production.index("#define TRANSFER_FILE_PAGE_SIZE"):
                         production.index("static int copy_sd_file(")]
    harness = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include "cJSON.h"
typedef int esp_err_t;
typedef struct { const char *folder; } httpd_req_t;
enum { ESP_OK, ESP_ERR_NO_MEM, ESP_ERR_NOT_FOUND };
enum { MALLOC_CAP_SPIRAM = 1, MALLOC_CAP_8BIT = 2 };
static struct { bool is_flash; } s_cfg;
static char root[256];
static size_t allocations, fail_at, live;
static unsigned responses;
static void *allocate(size_t size) {
    if (++allocations == fail_at) return NULL;
    void *memory = malloc(size);
    assert(memory); ++live; return memory;
}
static void deallocate(void *memory) {
    if (!memory) return;
    assert(live); --live; free(memory);
}
static void *heap_caps_calloc(size_t count, size_t size, int caps) {
    assert(caps == (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    void *memory = allocate(count * size);
    if (memory) memset(memory, 0, count * size);
    return memory;
}
static void heap_caps_free(void *memory) { deallocate(memory); }
static bool management_request(httpd_req_t *req) { (void)req; return true; }
static size_t httpd_req_get_url_query_len(httpd_req_t *req) { return req->folder ? strlen(req->folder) : 0; }
static esp_err_t httpd_req_get_url_query_str(httpd_req_t *req, char *out, size_t size) {
    assert(req->folder && strlen(req->folder) < size);
    snprintf(out, size, "%s", req->folder); return ESP_OK;
}
static esp_err_t httpd_query_key_value(const char *query, const char *key, char *out, size_t size) {
    if (!query[0] || strcmp(key, "path")) return ESP_ERR_NOT_FOUND;
    assert(strlen(query) < size); snprintf(out, size, "%s", query); return ESP_OK;
}
static bool sd_decode_relative(const char *input, char *out, bool empty) {
    assert(empty && !strcmp(input, "books")); strcpy(out, input); return true;
}
static bool sd_absolute(const char *relative, char *path, size_t size) {
    return snprintf(path, size, "%s%s%s", root, relative[0] ? "/" : "", relative) < (int)size;
}
static esp_err_t files_error(httpd_req_t *req, const char *status, const char *message) {
    (void)message;
    if (req->folder) { assert(!strcmp(status, "404 Not Found")); return ESP_ERR_NOT_FOUND; }
    assert(!strcmp(status, "500 Internal Server Error"));
    return ESP_ERR_NO_MEM;
}
static esp_err_t httpd_resp_set_type(httpd_req_t *req, const char *type) {
    (void)req; assert(!strcmp(type, "application/json; charset=utf-8")); return ESP_OK;
}
static esp_err_t httpd_resp_set_hdr(httpd_req_t *req, const char *key, const char *value) {
    (void)req; assert(!strcmp(key, "Cache-Control") && !strcmp(value, "no-store")); return ESP_OK;
}
static esp_err_t httpd_resp_sendstr(httpd_req_t *req, const char *body) {
    (void)req;
    assert(strstr(body, "\"total\":2") && strstr(body, "\"pages\":1"));
    assert(strstr(body, "\"name\":\"book.txt\"") && strstr(body, "\"name\":\"folder\""));
    assert(!strstr(body, "mimo") && !strstr(body, "MIMO"));
    ++responses; return ESP_OK;
}
'''
    harness += stage_prefix + "\n" + stage_check
    harness += function("hex_value", receiver) + "\n" + function("sd_credential_name", receiver) + "\n"
    harness += send_json + listing
    harness += r'''
int main(int argc, char **argv) {
    char path[512];
    assert(argc == 2 && strlen(argv[1]) < sizeof(root));
    snprintf(root, sizeof(root), "%s", argv[1]); assert(!mkdir(root, 0700));
    snprintf(path, sizeof(path), "%s/folder", root); assert(!mkdir(path, 0700));
    snprintf(path, sizeof(path), "%s/book.txt", root);
    FILE *book = fopen(path, "wb"); assert(book); assert(!fclose(book));
    char key[512], staging[512];
    snprintf(key, sizeof(key), "%s/MIMO.KEY", root);
    snprintf(staging, sizeof(staging), "%s/mimo.key.tmp", root);
    FILE *file = fopen(key, "wb"); assert(file && !fclose(file));
    file = fopen(staging, "wb"); assert(file && !fclose(file));
    cJSON_Hooks hooks = { .malloc_fn = allocate, .free_fn = deallocate };
    cJSON_InitHooks(&hooks);
    httpd_req_t req = {0};
    assert(files_list_handler(&req) == ESP_OK && responses == 1 && !live);
    size_t count = allocations;
    for (fail_at = 1; fail_at <= count; ++fail_at) {
        allocations = responses = 0;
        assert(files_list_handler(&req) == ESP_ERR_NO_MEM);
        assert(!live && !responses);
    }
    fail_at = allocations = responses = 0;
    assert(files_list_handler(&req) == ESP_OK && responses == 1 && !live);
    httpd_req_t missing = {.folder = "books"};
    assert(files_list_handler(&missing) == ESP_ERR_NOT_FOUND && responses == 1 && !live);
    char books[512]; struct stat st;
    snprintf(books, sizeof(books), "%s/books", root);
    assert(stat(books, &st) != 0);
    cJSON_InitHooks(NULL);
    assert(!unlink(key) && !unlink(staging));
    assert(!unlink(path));
    snprintf(path, sizeof(path), "%s/folder", root); assert(!rmdir(path));
    assert(!rmdir(root));
    printf("PASS: real directory listing releases all allocations at %zu failure points and recovers\n", count);
}
'''
    with tempfile.TemporaryDirectory(prefix="transfer-memory-host-") as temporary:
        work = Path(temporary)
        env, compiler = toolchain(work)
        source, binary = work / "test.c", work / "test"
        source.write_text(harness)
        cjson = ROOT / "managed_components/espressif__cjson/cJSON"
        subprocess.run(compiler + ["-std=gnu11", "-Wall", "-Wextra", "-Werror",
                       "-Wno-deprecated-declarations", "-g", "-fsanitize=address,undefined",
                       "-I" + str(cjson), str(source), str(cjson / "cJSON.c"),
                       "-o", str(binary)], env=env, check=True)
        subprocess.run([str(binary), str(work / "files")], env=env, check=True)


if __name__ == "__main__":
    main()
