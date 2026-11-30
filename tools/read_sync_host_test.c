// 独立目录模拟两台设备；测试使用真实交换与内容指纹，不启动无线电。
// Independent directories simulate readers; exercise real exchange and content hashes without radio.
#include <assert.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "book_progress.h"
#include "book_store.h"
#include "read_sync_exchange.h"

static rs_counts_t counts;
static bool fail_ack;
static unsigned fail_write, stop_after_ack, acks;
static bool corrupt_finish;
static bool never(void) { return false; }
static bool always(void) { return true; }
static void report(rs_counts_t c) { counts = c; }

esp_err_t book_store_existing_roots(book_store_root_t out[BOOK_STORE_ROOT_MAX], int* n) {
    *n = 1;
    strcpy(out[0].path, "books");
    return ESP_OK;
}
esp_err_t book_progress_list(book_progress_visit_fn fn, void* ctx) {
    (void)fn;
    (void)ctx;
    return ESP_OK;
}
static FILE* progress_file(const char* book, const char* mode) {
    char path[BOOK_STORE_PATH_MAX + 12];
    int len = snprintf(path, sizeof(path), "%s.progress", book);
    assert(len > 0 && (size_t)len < sizeof(path));
    return fopen(path, mode);
}
esp_err_t book_progress_sync_read(const char* book, uint32_t size, book_progress_t* p) {
    FILE* f = progress_file(book, "rb");
    if (!f) return errno == ENOENT ? ESP_ERR_NOT_FOUND : ESP_FAIL;
    assert(fread(p, sizeof(*p), 1, f) == 1 && !fclose(f));
    return p->file_size == size ? ESP_OK : ESP_ERR_NOT_FOUND;
}
esp_err_t book_progress_import(const char* book, const book_progress_t* p) {
    if (fail_write && !--fail_write) return ESP_FAIL;
    FILE* f = progress_file(book, "wb");
    assert(f && fwrite(p, sizeof(*p), 1, f) == 1);
    return fclose(f) ? ESP_FAIL : ESP_OK;
}
bool rs_message(rs_link_t* l, void* buf, size_t n, bool send) {
    if (send && fail_ack && n == 1) return false;
    if (send && n == 1 && stop_after_ack && ++acks == stop_after_ack) {
        // 模拟发送已被网络接受、但停网使对端读不到该帧。/ Accept the send, then lose its delivery when the link goes down.
        assert(!shutdown(l->fd, SHUT_WR));
        return true;
    }
    uint8_t wrong = 0;
    if (send && n == 1 && corrupt_finish) buf = &wrong;
    char* p = buf;
    while (n) {
        ssize_t k = send ? write(l->fd, p, n) : read(l->fd, p, n);
        if (k <= 0) return false;
        p += k;
        n -= k;
    }
    return true;
}
static void wait_ok(pid_t child) {
    int status;
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
}
static void sync_pair(const char* a, const char* b, bool drop, unsigned failure,
                      unsigned updates_a, unsigned updates_b, unsigned skipped_a) {
    int fd[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fd));
    pid_t kids[2];
    for (int i = 0; i < 2; i++) {
        kids[i] = fork();
        assert(kids[i] >= 0);
        if (kids[i]) continue;
        close(fd[1 - i]);
        assert(!chdir(i ? b : a));
        rs_link_t l = { .fd = fd[i] };
        fail_ack = i && drop;
        fail_write = i ? failure : 0;
        bool ok = rs_exchange(&l, !i, never, report) && rs_exchange_finish(&l, !i);
        close(l.fd);
        assert(ok == !(drop || failure) && !counts.incompatible);
        assert(counts.total == 1 && counts.completed == (unsigned)ok);
        assert(counts.updated == (i ? updates_b : updates_a));
        assert(counts.skipped == (i ? 0 : skipped_a));
        _exit(0);
    }
    close(fd[0]);
    close(fd[1]);
    wait_ok(kids[0]);
    wait_ok(kids[1]);
}
static void test_version(bool host, bool obsolete) {
    int fd[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fd));
    pid_t peer = fork();
    assert(peer >= 0);
    if (!peer) {
        close(fd[0]);
        rs_link_t l = { .fd = fd[1] };
        uint32_t send = obsolete ? UINT32_C(0x52530102) : RS_PROGRESS_VERSION, received = 0;
        if (host) assert(rs_message(&l, &send, sizeof(send), true));
        assert(rs_message(&l, &received, sizeof(received), false) && received == RS_PROGRESS_VERSION);
        if (!host) assert(rs_message(&l, &send, sizeof(send), true));
        char extra;
        assert(read(l.fd, &extra, 1) == 0);
        close(l.fd);
        _exit(0);
    }
    close(fd[1]);
    rs_link_t l = { .fd = fd[0] };
    assert(!rs_exchange(&l, host, always, report));
    assert(counts.incompatible == obsolete && !counts.total && !counts.updated);
    close(l.fd);
    wait_ok(peer);
}
static void put(const char* path, const char* data) {
    FILE* f = fopen(path, "wb");
    assert(f && fputs(data, f) >= 0 && !fclose(f));
}
static void expect(const char* path, const char* data) {
    FILE* f = fopen(path, "rb");
    char bytes[64];
    size_t len = strlen(data);
    assert(f && len < sizeof(bytes) && fread(bytes, 1, sizeof(bytes), f) == len);
    assert(!ferror(f) && !fclose(f) && !memcmp(bytes, data, len));
}
static void seed(const char* path, uint32_t size, uint16_t chapter, uint32_t offset) {
    book_progress_t p = { .file_size = size, .chapter = chapter, .byte_off = offset, .pct = 60 };
    assert(!book_progress_import(path, &p));
}
static void position(const char* path, uint32_t size, uint16_t chapter, uint32_t offset) {
    book_progress_t p;
    assert(!book_progress_sync_read(path, size, &p) && p.chapter == chapter && p.byte_off == offset);
}
static void unread(const char* path, uint32_t size) {
    book_progress_t p;
    assert(book_progress_sync_read(path, size, &p) == ESP_ERR_NOT_FOUND);
}
static void setup(const char* device, const char* copy) {
    assert(!mkdir(device, 0700) && !chdir(device) && !mkdir("books", 0700));
    put(copy, "abc");
    assert(!chdir(".."));
}
static void finish_pair(bool lose_last_ack) {
    const char* devices[] = { "ap", "sta" };
    char path[64], data[24];
    int fds[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
    pid_t kids[2];
    for (int i = 0; i < 2; i++) {
        kids[i] = fork();
        assert(kids[i] >= 0);
        if (kids[i]) continue;
        close(fds[1 - i]);
        assert(!chdir(devices[i]));
        rs_link_t link = { .fd = fds[i] };
        stop_after_ack = !i && lose_last_ack ? 6 : 0;
        bool books_ok = rs_exchange(&link, !i, never, report);
        bool ok = books_ok && rs_exchange_finish(&link, !i);
        close(link.fd);
        // 旧版会把 books_ok 当作创建方的成功。/ Previously books_ok alone made the host report success.
        assert(books_ok == (!i || !lose_last_ack) && ok == !lose_last_ack);
        assert(counts.total == 6u && counts.completed == (i && lose_last_ack ? 5u : 6u));
        assert(counts.updated == (i && lose_last_ack ? 6u : 0u));
        _exit(0);
    }
    close(fds[0]);
    close(fds[1]);
    wait_ok(kids[0]);
    wait_ok(kids[1]);
    assert(!chdir("sta"));
    for (unsigned j = 0; j < 6; j++) {
        snprintf(path, sizeof(path), "books/book-%u.txt", j);
        snprintf(data, sizeof(data), "book-%u", j);
        position(path, strlen(data), 1, 2);
    }
    assert(!chdir(".."));
}
static void finish_cases(void) {
    for (unsigned i = 0; i < 2; i++) {
        const char* dir = i ? "sta" : "ap";
        assert(!mkdir(dir, 0700) && !chdir(dir) && !mkdir("books", 0700));
        for (unsigned j = 0; j < 6; j++) {
            char path[64], data[24];
            snprintf(path, sizeof(path), "books/book-%u.txt", j);
            snprintf(data, sizeof(data), "book-%u", j);
            put(path, data);
            if (!i) seed(path, strlen(data), 1, 2);
        }
        assert(!chdir(".."));
    }
    finish_pair(true);
    finish_pair(false);
}
static void reject_bad_finish(bool host) {
    int fds[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
        close(fds[0]);
        rs_link_t peer = { .fd = fds[1] };
        corrupt_finish = true;
        assert(rs_exchange_finish(&peer, !host) == !host);
        close(peer.fd);
        _exit(0);
    }
    close(fds[1]);
    rs_link_t link = { .fd = fds[0] };
    assert(!rs_exchange_finish(&link, host));
    close(link.fd);
    wait_ok(child);
}
int main(int argc, char** argv) {
    assert(argc == 2 && !chdir(argv[1]));
    signal(SIGPIPE, SIG_IGN);
    finish_cases();
    reject_bad_finish(true);
    reject_bad_finish(false);
    test_version(true, true);
    test_version(false, true);
    test_version(true, false);
    const char *a = "books/one.txt", *b = "books/renamed.txt", *alias = "books/alias.txt";
    setup("a", a);
    setup("b", b);
    assert(!chdir("a"));
    seed(a, 3, 1, 9);
    put("books/same-title.txt", "abe");
    seed("books/same-title.txt", 3, 0, 1);
    put("books/absent.txt", "longer");
    seed("books/absent.txt", 6, 0, 1);
    put("books/marks-only.txt", "bookmarks only");
    put("books/local-only.txt", "local bookmarks with no progress");
    put("books/one.txt.marks", "local bookmark A");
    put("books/marks-only.txt.marks", "do not synchronize");
    put("books/local-only.txt.marks", "do not count as skipped");
    assert(!chdir("../b"));
    put(alias, "abc");
    put("books/same-title.txt", "abd");
    put("books/marks-only.txt", "bookmarks only");
    put("books/renamed.txt.marks", "different local bookmark B");
    assert(!chdir(".."));

    // 未读、同书改名和多副本可续读；提交部分副本或丢失确认不能算完成。
    // Import unread or renamed copies and aliases; a partial write or lost ack never counts as complete.
    sync_pair("a", "b", false, 1, 0, 0, 2);
    sync_pair("a", "b", false, 2, 0, 1, 2);
    sync_pair("a", "b", true, 0, 0, 1, 2);
    sync_pair("a", "b", false, 0, 0, 0, 2);
    assert(!chdir("b"));
    position(b, 3, 1, 9);
    position(alias, 3, 1, 9);
    unread("books/same-title.txt", 3);
    unread("books/marks-only.txt", 14);
    assert(access("books/absent.txt", F_OK) < 0 && access("books/marks-only.txt.marks", F_OK) < 0);
    seed(alias, 3, 2, 1);
    assert(!chdir(".."));
    sync_pair("a", "b", false, 0, 1, 1, 2);
    assert(!chdir("a"));
    position(a, 3, 2, 1);
    expect("books/one.txt.marks", "local bookmark A");
    expect("books/marks-only.txt.marks", "do not synchronize");
    expect("books/local-only.txt.marks", "do not count as skipped");
    assert(!chdir("../b"));
    position(b, 3, 2, 1);
    expect("books/renamed.txt.marks", "different local bookmark B");
    assert(access("books/alias.txt.marks", F_OK) < 0 && access("rsync", F_OK) < 0);
    puts("reading sync: progress only, renamed/unread/alias, full content match, partial writes, final book ack loss (6/6 vs 5/6 cannot report success), invalid finish markers, retry, cancellation and wire version passed");
    return 0;
}
