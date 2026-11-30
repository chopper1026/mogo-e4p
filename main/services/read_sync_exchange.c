// 仅交换阅读位置；固定宽度小端字段只在配对后的兼容设备间传递。
// Exchange reading positions only, using fixed-width little-endian fields between paired, compatible readers.
#include "read_sync_exchange.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "book_file_path.h"
#include "book_store.h"
#include "book_progress.h"
#include "psa/crypto.h"
#include "settings.h"

#define MAX_BOOKS 65536u
typedef struct {
    uint8_t id[32];
    uint32_t size, has_progress;
} identity_t;
typedef struct {
    identity_t item;
    char* path;
} file_t;
typedef struct {
    file_t* v;
    size_t n, cap;
} inventory_t;
typedef struct {
    uint32_t offset;
    uint16_t chapter;
    uint8_t progress, pct;
} summary_t;
_Static_assert(
    sizeof(identity_t) == 40 && sizeof(summary_t) == 8 &&
        __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__,
    "sync wire layout");
static bool add_file(inventory_t* v, const char* path, uint32_t size) {
    if (v->n == v->cap) {
        size_t n = v->cap ? v->cap * 2 : 32;
        void* p = n <= MAX_BOOKS ? realloc(v->v, n * sizeof(*v->v)) : NULL;
        if (!p) return false;
        v->v = p;
        v->cap = n;
    }
    char* p = strdup(path);
    if (!p) return false;
    v->v[v->n++] = (file_t){ .path = p, .item.size = size };
    return true;
}
typedef struct {
    inventory_t* v;
    book_store_root_t* roots;
    int nr;
    bool (*cancel)(void);
    bool ok;
} history_walk_t;
static bool add_history(const char* path, const book_progress_t* p, void* ctx) {
    history_walk_t* w = ctx;
    if (w->cancel()) return w->ok = false;
    if (!book_file_path_supported(path)) return true;
    // 书根内已扫描；卡外或已删除的历史路径不作占位。/ Roots are already indexed; do not create placeholders for missing media or books.
    for (int i = 0; i < w->nr; i++) {
        size_t n = strlen(w->roots[i].path);
        if (!strncmp(w->roots[i].path, path, n) && path[n] == '/') return true;
    }
    if (strncmp(path, "/sdcard/", 8) && strncmp(path, "/flash/", 7)) return true;
    struct stat st;
    if (stat(path, &st)) return w->ok = errno == ENOENT || errno == ENOTDIR;
    if (!S_ISREG(st.st_mode) || st.st_size != p->file_size) return true;
    return w->ok = add_file(w->v, path, p->file_size);
}
static bool scan(inventory_t* v, const char* dir, bool (*cancel)(void)) {
    // 目录栈用堆；读取子目录前关闭父目录。/ Heap directory stack; close each parent before opening a child.
    typedef struct node {
        struct node* next;
        char path[BOOK_STORE_PATH_MAX];
    } node_t;
    node_t* head = malloc(sizeof(*head));
    if (!head) return false;
    head->next = NULL;
    strcpy(head->path, dir);
    bool ok = true;
    while (ok && head) {
        node_t* d = head;
        head = d->next;
        DIR* fp = opendir(d->path);
        if (!fp) ok = false;
        while (ok) {
            errno = 0;
            struct dirent* ent = readdir(fp);
            if (!ent) {
                ok = !errno;
                break;
            }
            if (cancel()) {
                ok = false;
                break;
            }
            if (ent->d_name[0] == '.') continue;
            char path[BOOK_STORE_PATH_MAX];
            if (snprintf(path, sizeof(path), "%s/%s", d->path, ent->d_name) >= (int)sizeof(path))
                continue;
            struct stat st;
            if (stat(path, &st)) {
                ok = false;
                break;
            }
            if (S_ISDIR(st.st_mode)) {
                node_t* n = malloc(sizeof(*n));
                if (!n) {
                    ok = false;
                    break;
                }
                strcpy(n->path, path);
                n->next = head;
                head = n;
            } else if (
                S_ISREG(st.st_mode) && st.st_size > 0 && (uint64_t)st.st_size <= UINT32_MAX &&
                book_file_path_supported(path)) {
                ok = add_file(v, path, st.st_size);
            }
        }
        if (fp) closedir(fp);
        free(d);
    }
    while (head) {
        node_t* n = head->next;
        free(head);
        head = n;
    }
    return ok;
}
// 仅在明确发起的同步会话中扫描大小匹配的原文件。/ Hash size-matched source files only during an explicit sync.
static bool hash_book(file_t* f, bool (*cancel)(void)) {
    FILE* fp = fopen(f->path, "rb");
    if (!fp) return false;
    uint8_t* buf = malloc(8192);
    size_t got, len = 0;
    uint64_t total = 0;
    psa_hash_operation_t h = PSA_HASH_OPERATION_INIT;
    bool ok = buf && psa_crypto_init() == PSA_SUCCESS &&
              psa_hash_setup(&h, PSA_ALG_SHA_256) == PSA_SUCCESS;
    while (ok && !cancel() && (got = fread(buf, 1, 8192, fp))) {
        total += got;
        ok = psa_hash_update(&h, buf, got) == PSA_SUCCESS;
    }
    ok = ok && !cancel() && !ferror(fp) && total == f->item.size &&
         psa_hash_finish(&h, f->item.id, sizeof(f->item.id), &len) == PSA_SUCCESS &&
         len == sizeof(f->item.id);
    psa_hash_abort(&h);
    if (fclose(fp)) ok = false;
    free(buf);
    return ok;
}
static int by_id(const void* a, const void* b) {
    return memcmp(a, b, 32);
}
static int by_size(const void* a, const void* b) {
    uint32_t x = *(const uint32_t*)a, y = *(const uint32_t*)b;
    return (x > y) - (x < y);
}
static bool array(rs_link_t* l, void* data, size_t n, size_t width, bool send) {
    uint8_t* p = data;
    while (n) {
        size_t m = n > RS_FRAME / width ? RS_FRAME / width : n;
        if (!rs_message(l, p, m * width, send)) return false;
        p += m * width;
        n -= m;
    }
    return true;
}
static bool list(rs_link_t* l, bool send, void** items, uint32_t* count, size_t width) {
    if (!rs_message(l, count, 4, send) || *count > MAX_BOOKS) return false;
    if (!send && *count) {
        *items = calloc(*count, width);
        if (!*items) return false;
    }
    return array(l, *items, *count, width, send);
}
static bool swap_list(
    rs_link_t* l, bool host, void* mine, uint32_t n, void** other, uint32_t* count, size_t width) {
    return host ? (list(l, false, other, count, width) && list(l, true, &mine, &n, width))
                : (list(l, true, &mine, &n, width) && list(l, false, other, count, width));
}
static bool state(rs_link_t* l, bool send, summary_t* s) {
    return rs_message(l, s, sizeof(*s), send) && s->progress <= 1 && s->pct <= 100;
}
static bool later(uint16_t chapter, uint32_t offset, uint16_t old_chapter, uint32_t old_offset) {
    return chapter > old_chapter || (chapter == old_chapter && offset > old_offset);
}
static bool collect(const file_t* f, summary_t* s) {
    book_progress_t p;
    esp_err_t e = book_progress_sync_read(f->path, f->item.size, &p);
    if (e == ESP_ERR_NOT_FOUND) return true;
    if (e != ESP_OK) return false;
    if (!s->progress || later(p.chapter, p.byte_off, s->chapter, s->offset)) {
        *s = (summary_t){ .offset = p.byte_off, .chapter = p.chapter, .progress = 1, .pct = p.pct };
    }
    return true;
}
static bool one(
    rs_link_t* l, bool host, file_t* files, size_t count, rs_counts_t* stats,
    bool (*cancel)(void)) {
    summary_t a = { 0 }, b = { 0 };
    for (size_t j = 0; j < count; j++)
        if (cancel() || !collect(files + j, &a)) return false;
    if (!(host ? (state(l, false, &b) && state(l, true, &a))
               : (state(l, true, &a) && state(l, false, &b))))
        return false;
    if (b.progress && (!a.progress || later(b.chapter, b.offset, a.chapter, a.offset))) a = b;
    bool changed = false;
    for (size_t j = 0; j < count && a.progress; j++) {
        if (cancel()) return false;
        book_progress_t p;
        esp_err_t e = book_progress_sync_read(files[j].path, files[j].item.size, &p);
        if (e != ESP_OK && e != ESP_ERR_NOT_FOUND) return false;
        if (e == ESP_ERR_NOT_FOUND || later(a.chapter, a.offset, p.chapter, p.byte_off)) {
            p = (book_progress_t){ .file_size = files[j].item.size,
                                   .chapter = a.chapter,
                                   .byte_off = a.offset,
                                   .pct = a.pct,
                                   .px = app_settings_book_px() };
            if (book_progress_import(files[j].path, &p) != ESP_OK) return false;
            // 同书多副本只计一次；即使后续副本或对端确认失败也保留计数。
            // Count a content group once, even if a later alias or acknowledgement fails.
            if (!changed) {
                stats->updated++;
                changed = true;
            }
        }
    }
    uint8_t ack = 1;
    return !cancel() && rs_message(l, &ack, 1, !host) && ack == 1 &&
           rs_message(l, &ack, 1, host) && ack == 1;
}
bool rs_exchange(rs_link_t* l, bool host, bool (*cancel)(void), void (*report)(rs_counts_t)) {
    uint32_t version = RS_PROGRESS_VERSION, peer = version;
    bool ok = false;
    inventory_t v = { 0 };
    rs_counts_t stats = { 0 };
    uint32_t *sizes = NULL, *other_sizes = NULL, on = 0;
    identity_t *ids = NULL, *remote = NULL;
    uint32_t n = 0, rn = 0;
    book_store_root_t roots[BOOK_STORE_ROOT_MAX];
    int nr = 0;
    if (host ? (!rs_message(l, &peer, 4, false) || !rs_message(l, &version, 4, true))
             : (!rs_message(l, &version, 4, true) || !rs_message(l, &peer, 4, false)))
        goto end;
    if (peer != version) {
        stats.incompatible = true;
        goto end;
    }
    if (cancel() || book_store_existing_roots(roots, &nr) != ESP_OK) goto end;
    for (int i = 0; i < nr; i++)
        if (!scan(&v, roots[i].path, cancel)) goto end;
    history_walk_t w = { &v, roots, nr, cancel, true };
    if (book_progress_list(add_history, &w) != ESP_OK || !w.ok) goto end;
    sizes = calloc(v.n + 1, 4);
    ids = calloc(v.n + 1, sizeof(*ids));
    if (!sizes || !ids) goto end;
    for (size_t i = 0; i < v.n; i++) sizes[i] = v.v[i].item.size;
    if (!swap_list(l, host, sizes, v.n, (void**)&other_sizes, &on, 4)) goto end;
    if (on) qsort(other_sizes, on, 4, by_size);
    for (size_t i = 0; i < v.n; i++) {
        if (cancel()) goto end;
        file_t* f = v.v + i;
        summary_t s = { 0 };
        if (!collect(f, &s)) goto end;
        bool candidate = on && bsearch(&f->item.size, other_sizes, on, 4, by_size);
        // 不匹配的文件只在本机计入跳过项，不发送路径或书名。/ Count unmatched progress locally without sending a path or title.
        if (!candidate) {
            stats.skipped += s.progress;
            free(f->path);
            f->path = NULL;
            continue;
        }
        if (!hash_book(f, cancel)) goto end;
        f->item.has_progress = s.progress;
        ids[n++] = f->item;
    }
    size_t keep = 0;
    for (size_t i = 0; i < v.n; i++)
        if (v.v[i].path) v.v[keep++] = v.v[i];
    v.n = keep;
    if (!swap_list(l, host, ids, n, (void**)&remote, &rn, sizeof(*ids))) goto end;
    if (rn) qsort(remote, rn, sizeof(*ids), by_id);
    if (v.n) qsort(v.v, v.n, sizeof(*v.v), by_id);
    for (int pass = 0; pass < 2; pass++) {
        if (pass) report(stats);
        for (size_t i = 0; i < v.n;) {
            size_t j = i + 1;
            bool hist = v.v[i].item.has_progress;
            while (j < v.n && !by_id(&v.v[i], &v.v[j])) hist |= v.v[j++].item.has_progress;
            identity_t* r = rn ? bsearch(&v.v[i].item, remote, rn, sizeof(*ids), by_id) : NULL;
            if (r) {
                while (r > remote && !by_id(r, r - 1)) r--;
                for (; r < remote + rn && !by_id(r, &v.v[i]); r++) {
                    if (r->size != v.v[i].item.size || r->has_progress > 1) goto end;
                    hist |= r->has_progress;
                }
                if (hist) {
                    if (!pass)
                        stats.total++;
                    else {
                        if (cancel() || !one(l, host, &v.v[i], j - i, &stats, cancel)) goto end;
                        stats.completed++;
                        report(stats);
                    }
                }
            } else if (!pass && hist)
                stats.skipped++;
            i = j;
        }
    }
    ok = true;
end:
    report(stats);
    for (size_t i = 0; i < v.n; i++) free(v.v[i].path);
    free(v.v);
    free(ids);
    free(remote);
    free(sizes);
    free(other_sizes);
    return ok;
}


bool rs_exchange_finish(rs_link_t* link, bool host) {
    enum { JOIN_DONE = 0x4a, HOST_DONE = 0x48 };
    uint8_t join = JOIN_DONE, creator = HOST_DONE;
    if (host)
        return rs_message(link, &join, sizeof(join), false) && join == JOIN_DONE &&
               rs_message(link, &creator, sizeof(creator), true);
    return rs_message(link, &join, sizeof(join), true) &&
           rs_message(link, &creator, sizeof(creator), false) && creator == HOST_DONE;
}
