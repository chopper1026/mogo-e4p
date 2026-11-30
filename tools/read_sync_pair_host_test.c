// 用 IDF 自带的 PSA 验证免输码握手与加密帧。/ Exercise code-free negotiation and encrypted frames with IDF's PSA.
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include "read_sync_secure.h"

static bool tamper;
static bool io(int fd, void* data, size_t n, bool writing) {
    uint8_t* p = data;
    if (tamper && writing && n > 4) {
        tamper = false;
        p[n - 1] ^= 1;
    }
    while (n) {
        ssize_t k = writing ? write(fd, p, n) : read(fd, p, n);
        if (k <= 0) return false;
        p += k;
        n -= k;
    }
    return true;
}

static void round_trip(void) {
    int fds[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
    pid_t child = fork();
    assert(child >= 0);
    bool host = child != 0;
    close(fds[host]);
    rs_link_t l = { .fd = fds[!host], .io = io };
    assert(rs_pair(&l, host));
    char msg[40] = "", expect[40];
    assert(!rs_message(&l, msg, 0, true));
    assert(!rs_message(&l, msg, RS_FRAME + 1, true));
    for (int i = 0; i < 8; i++) {
        bool write = host == (i % 3 == 0);
        snprintf(expect, sizeof(expect), "book %d", i);
        if (write) strcpy(msg, expect);
        assert(rs_message(&l, msg, sizeof(msg), write) && !strcmp(msg, expect));
    }
    assert(l.tx_seq == (host ? 4 : 6) && l.rx_seq == (host ? 6 : 4));
    // 接收方必须拒绝被改动的认证标签。/ The receiver must reject a corrupted authentication tag.
    tamper = host;
    assert(rs_message(&l, msg, sizeof(msg), host) == host);
    rs_link_close(&l);
    assert(!rs_message(&l, msg, sizeof(msg), true));
    close(l.fd);
    if (!host) _exit(0);
    int result;
    assert(waitpid(child, &result, 0) == child && WIFEXITED(result) && !WEXITSTATUS(result));
}

static void bad_hello(const char* magic, size_t len) {
    int fds[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
    uint8_t hello[sizeof("MOGO-RS2-KEY") + 65] = { 0 };
    memcpy(hello, magic, strlen(magic) + 1);
    hello[sizeof("MOGO-RS2-KEY")] = 4;
    assert(io(fds[0], hello, len, true));
    assert(!shutdown(fds[0], SHUT_WR));
    rs_link_t l = { .fd = fds[1], .io = io };
    assert(!rs_pair(&l, true) && !l.key);
    rs_link_close(&l);
    close(fds[0]);
    close(fds[1]);
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    round_trip();
    bad_hello("MOGO-RS1-KEY", sizeof("MOGO-RS2-KEY") + 65);
    bad_hello("MOGO-RS2-KEY", sizeof("MOGO-RS2-KEY") + 65);
    bad_hello("MOGO-RS2-KEY", 5);
    puts("reading sync: code-free key exchange, directional AEAD, corrupt tag, old/truncated hello and invalid curve point passed");
}
