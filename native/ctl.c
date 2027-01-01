// Local Unix domain socket IPC for `kaiju ctl` remote control and scripting.
#include "shim.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#define CTL_MAX_CLIENTS 128
#define CTL_MAX_REQ (1u << 20)
#define CTL_MAX_RESP (16u << 20)

typedef struct {
    int fd;
    pid_t pid;
    uint32_t req_id;
    char *in;
    size_t in_len, in_cap;
    char *out;
    size_t out_len, out_at;
    bool dispatched;
    bool subscribed;
} CtlClient;

static int listen_fd = -1;
static char ctl_path[108];
static CtlClient *clients[CTL_MAX_CLIENTS];
static uint32_t next_req_id = 1;
static uint32_t sub_count = 0;

static uint8_t *call_resp;
static size_t call_resp_len;

static bool ctl_peer_same_uid(int fd) {
    struct ucred cred = {.pid = -1, .uid = (uid_t)-1, .gid = (gid_t)-1};
    socklen_t len = sizeof cred;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) < 0) return false;
    return cred.uid == getuid();
}

static bool ctl_socket_is_live(const char *path) {
    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    if (!path || strlen(path) >= sizeof addr.sun_path) return false;
    strcpy(addr.sun_path, path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    int r = connect(fd, (struct sockaddr *)&addr, sizeof addr);
    int err = errno;
    close(fd);
    return r == 0 || err == EINPROGRESS || err == EAGAIN;
}

const char *kj_ctl_path(void) { return ctl_path[0] ? ctl_path : NULL; }

// Build the default directory for Kaiju sockets: `$XDG_RUNTIME_DIR/kaiju` or `/tmp/kaiju-<uid>`.
// Returns the required length (so callers can detect truncation when ret >= room).
size_t kj_ctl_dir(uint8_t *to, size_t room) {
    const char *rt = getenv("XDG_RUNTIME_DIR");
    int n;
    if (rt && *rt) n = snprintf((char *)to, room, "%s/kaiju", rt);
    else n = snprintf((char *)to, room, "/tmp/kaiju-%u", (unsigned)getuid());
    if (n < 0) return 0;
    return (size_t)n;
}

static void drop_client(CtlClient *c) {
    if (!c) return;
    if (c->subscribed && sub_count > 0) sub_count--;
    if (c->fd >= 0) {
        kj_unwatch_fd(c->fd);
        close(c->fd);
    }
    for (int i = 0; i < CTL_MAX_CLIENTS; i++) if (clients[i] == c) { clients[i] = NULL; break; }
    free(c->in);
    free(c->out);
    free(c);
}

static void on_sub_read(int fd, void *data) {
    CtlClient *c = data;
    char tmp[256];
    ssize_t n = read(fd, tmp, sizeof tmp);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) drop_client(c);
}

static void on_client_write(int fd, void *data) {
    CtlClient *c = data;
    while (c->out_at < c->out_len) {
        ssize_t n = send(fd, c->out + c->out_at, c->out_len - c->out_at, MSG_NOSIGNAL);
        if (n > 0) { c->out_at += (size_t)n; continue; }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        break;
    }
    drop_client(c);
}

static void on_client_read(int fd, void *data) {
    CtlClient *c = data;
    if (c->dispatched) return;
    bool eof = false;
    while (true) {
        if (c->in_cap - c->in_len < 4096) {
            size_t cap = c->in_cap ? c->in_cap * 2 : 4096;
            if (cap > CTL_MAX_REQ + 2) cap = CTL_MAX_REQ + 2;
            if (c->in_len >= CTL_MAX_REQ + 1) { drop_client(c); return; }
            char *next = realloc(c->in, cap);
            if (!next) { drop_client(c); return; }
            c->in = next;
            c->in_cap = cap;
        }
        ssize_t n = read(fd, c->in + c->in_len, c->in_cap - c->in_len - 1);
        if (n > 0) { c->in_len += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) break;
        eof = true;
        break;
    }
    char *nl = c->in ? memchr(c->in, '\n', c->in_len) : NULL;
    if (!nl && !eof) return;
    size_t len = nl ? (size_t)(nl - c->in) : c->in_len;
    if (len == 0 || len > CTL_MAX_REQ) { drop_client(c); return; }
    c->dispatched = true;
    kj_unwatch_fd(fd);
    c->req_id = next_req_id++;
    if (c->req_id == 0) c->req_id = next_req_id++;
    kj_push((KjEvent){.kind = EV_CTL, .a = c->req_id, .b = (uint32_t)c->pid}, c->in, len);
}

static void on_accept(int fd, void *data) {
    (void)data;
    while (true) {
        int cfd = accept4(fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (cfd < 0) {
            if (errno == EINTR) continue;
            return;
        }
        if (!ctl_peer_same_uid(cfd)) { close(cfd); continue; }
        int slot = -1;
        for (int i = 0; i < CTL_MAX_CLIENTS; i++) if (!clients[i]) { slot = i; break; }
        if (slot < 0) { close(cfd); continue; }
        CtlClient *c = calloc(1, sizeof *c);
        if (!c) { close(cfd); continue; }
        c->fd = cfd;
        struct ucred peer = {0};
        socklen_t peer_len = sizeof peer;
        if (getsockopt(cfd, SOL_SOCKET, SO_PEERCRED, &peer, &peer_len) == 0) c->pid = peer.pid;
        clients[slot] = c;
        kj_watch_fd(cfd, on_client_read, c);
    }
}

static bool make_dir_0700(const char *path) {
    char tmp[256];
    size_t n = strlen(path);
    if (n == 0 || n >= sizeof tmp) return false;
    memcpy(tmp, path, n + 1);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            mkdir(tmp, 0700);
            *p = '/';
        }
    }
    if (mkdir(tmp, 0700) < 0 && errno != EEXIST) return false;
    struct stat st;
    if (lstat(tmp, &st) < 0) return false;
    if (!S_ISDIR(st.st_mode) || st.st_uid != getuid()) return false;
    if ((st.st_mode & 0777) != 0700 && chmod(tmp, 0700) < 0) return false;
    return true;
}

// Start listening on a local Unix socket. If `path_len == 0`, choose `$XDG_RUNTIME_DIR/kaiju/kaiju-<pid>.sock`.
bool kj_ctl_start(const uint8_t *path, size_t path_len, uint8_t *out, size_t room, size_t *out_len) {
    *out_len = 0;
    if (listen_fd >= 0) {
        size_t n = strlen(ctl_path);
        if (n > room) n = room;
        if (n > 0) memcpy(out, ctl_path, n);
        *out_len = n;
        return true;
    }
    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    if (path_len > 0) {
        if (path_len >= sizeof addr.sun_path) return false;
        memcpy(addr.sun_path, path, path_len);
        addr.sun_path[path_len] = 0;
        const char *slash = strrchr(addr.sun_path, '/');
        if (slash && slash > addr.sun_path) {
            char dir[108];
            size_t dn = (size_t)(slash - addr.sun_path);
            if (dn < sizeof dir) {
                memcpy(dir, addr.sun_path, dn);
                dir[dn] = 0;
                // Only enforce ownership on newly created dirs; explicit custom paths in /tmp may be shared.
                mkdir(dir, 0700);
            }
        }
    } else {
        char dir[96];
        size_t dn = kj_ctl_dir((uint8_t *)dir, sizeof dir);
        if (dn == 0 || dn >= sizeof dir) return false;
        dir[dn] = 0;
        if (!make_dir_0700(dir)) return false;
        int n = snprintf(addr.sun_path, sizeof addr.sun_path, "%s/kaiju-%ld.sock", dir, (long)getpid());
        if (n <= 0 || (size_t)n >= sizeof addr.sun_path) return false;
    }
    if (ctl_socket_is_live(addr.sun_path)) return false;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    unlink(addr.sun_path);
    int ok = bind(fd, (struct sockaddr *)&addr, sizeof addr);
    if (ok < 0 || chmod(addr.sun_path, 0600) < 0 || listen(fd, 16) < 0) {
        close(fd);
        unlink(addr.sun_path);
        return false;
    }
    listen_fd = fd;
    size_t len = strlen(addr.sun_path);
    memcpy(ctl_path, addr.sun_path, len + 1);
    kj_watch_fd(listen_fd, on_accept, NULL);
    size_t copy = len < room ? len : room;
    if (copy > 0) memcpy(out, ctl_path, copy);
    *out_len = copy;
    return true;
}

// The sessions of the programs that belong to the window, such as the hooks of a plugin.
#define MAX_SESSIONS 256
static pid_t sessions[MAX_SESSIONS];
static size_t next_session;

// The program that the window started last belongs to the window. Its session replaces one without programs, or else the oldest one.
void kj_ctl_trust(void) {
    pid_t sid = kj_last_session();
    if (sid <= 0) return;
    size_t at = next_session;
    for (size_t i = 0; i < MAX_SESSIONS; i++) {
        size_t k = (next_session + i) % MAX_SESSIONS;
        if (sessions[k] == 0 || (kill(-sessions[k], 0) < 0 && errno == ESRCH)) { at = k; break; }
    }
    sessions[at] = sid;
    next_session = (at + 1) % MAX_SESSIONS;
}

bool kj_ctl_trusts(int32_t sid) {
    for (size_t i = 0; i < MAX_SESSIONS; i++) if (sid > 0 && sessions[i] == sid) return true;
    return false;
}

// The client of a request that waits for its answer went away.
static void on_held_gone(int fd, void *data) {
    (void)fd;
    CtlClient *c = data;
    uint32_t id = c->req_id;
    drop_client(c);
    kj_push((KjEvent){.kind = EV_CTL, .a = id, .c = 1}, NULL, 0);
}

// The answer to this request comes later. The client already closed its side for writing, so only the end of the connection counts.
void kj_ctl_hold(uint32_t req_id) {
    for (int i = 0; i < CTL_MAX_CLIENTS; i++) {
        CtlClient *c = clients[i];
        if (c && c->req_id == req_id) { kj_watch_fd_events(c->fd, 0, on_held_gone, c); return; }
    }
}

// Send a JSON response line to the waiting client and close its connection.
void kj_ctl_reply(uint32_t req_id, const uint8_t *data, size_t len) {
    CtlClient *c = NULL;
    for (int i = 0; i < CTL_MAX_CLIENTS; i++) {
        if (clients[i] && clients[i]->req_id == req_id) { c = clients[i]; break; }
    }
    if (!c) return;
    free(c->out);
    c->out = malloc(len + 1);
    if (!c->out) { drop_client(c); return; }
    memcpy(c->out, data, len);
    c->out[len] = '\n';
    c->out_len = len + 1;
    c->out_at = 0;
    while (c->out_at < c->out_len) {
        ssize_t n = send(c->fd, c->out + c->out_at, c->out_len - c->out_at, MSG_NOSIGNAL);
        if (n > 0) { c->out_at += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) {
            kj_unwatch_fd(c->fd);
            kj_watch_fd_events(c->fd, POLLOUT, on_client_write, c);
            return;
        }
        break;
    }
    drop_client(c);
}

// Keep an open client connection in streaming event subscriber mode.
void kj_ctl_subscribe(uint32_t req_id) {
    CtlClient *c = NULL;
    for (int i = 0; i < CTL_MAX_CLIENTS; i++) {
        if (clients[i] && clients[i]->req_id == req_id) { c = clients[i]; break; }
    }
    if (!c) return;
    const char *ack = "{\"ok\":true,\"subscribed\":true}\n";
    size_t ack_len = strlen(ack);
    size_t sent = 0;
    while (sent < ack_len) {
        ssize_t n = send(c->fd, ack + sent, ack_len - sent, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n > 0) { sent += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        drop_client(c);
        return;
    }
    c->subscribed = true;
    sub_count++;
    kj_watch_fd(c->fd, on_sub_read, c);
}

uint32_t kj_ctl_subscribers(void) { return sub_count; }

// Non-blockingly push one JSON event line to every subscribed client. Never stalls the terminal.
void kj_ctl_emit(const uint8_t *data, size_t len) {
    if (sub_count == 0 || !data || len == 0) return;
    char stack_buf[2048];
    char *line = len + 1 <= sizeof stack_buf ? stack_buf : malloc(len + 1);
    if (!line) return;
    memcpy(line, data, len);
    line[len] = '\n';
    size_t total = len + 1;
    for (int i = 0; i < CTL_MAX_CLIENTS; i++) {
        CtlClient *c = clients[i];
        if (!c || !c->subscribed) continue;
        size_t sent = 0;
        bool failed = false;
        while (sent < total) {
            ssize_t n = send(c->fd, line + sent, total - sent, MSG_NOSIGNAL | MSG_DONTWAIT);
            if (n > 0) { sent += (size_t)n; continue; }
            if (n < 0 && errno == EINTR) continue;
            failed = true;
            break;
        }
        if (failed) drop_client(c);
    }
    if (line != stack_buf) free(line);
}

// Client side: subscribe and stream newline-delimited JSON events to stdout until closed.
// The result is 0 at the end, -1 when there is no window, or the length of the answer of a window that refuses.
int32_t kj_ctl_stream(const uint8_t *path, size_t path_len, const uint8_t *req, size_t req_len) {
    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    if (path_len == 0 || path_len >= sizeof addr.sun_path) return -1;
    memcpy(addr.sun_path, path, path_len);
    addr.sun_path[path_len] = 0;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct timeval stv = {.tv_sec = 5, .tv_usec = 0};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &stv, sizeof stv);
    if (connect(fd, (struct sockaddr *)&addr, sizeof addr) < 0 || !ctl_peer_same_uid(fd)) {
        close(fd);
        return -1;
    }
    size_t sent = 0;
    while (sent < req_len) {
        ssize_t n = send(fd, req + sent, req_len - sent, MSG_NOSIGNAL);
        if (n > 0) { sent += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        close(fd);
        return -1;
    }
    char nl = '\n';
    while (send(fd, &nl, 1, MSG_NOSIGNAL) < 0) {
        if (errno == EINTR) continue;
        close(fd);
        return -1;
    }
    char buf[4096];
    bool first = true;
    while (true) {
        ssize_t n = read(fd, buf, sizeof buf);
        if (n > 0) {
            static const char no[] = "{\"ok\":false";
            if (first && (size_t)n >= sizeof no && memcmp(buf, no, sizeof no - 1) == 0) {
                while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) n--;
                free(call_resp);
                call_resp = malloc((size_t)n + 1);
                if (call_resp) { memcpy(call_resp, buf, (size_t)n); call_resp[n] = 0; }
                call_resp_len = call_resp ? (size_t)n : 0;
                close(fd);
                return call_resp ? (int32_t)n : -1;
            }
            first = false;
            size_t off = 0;
            while (off < (size_t)n) {
                ssize_t w = write(STDOUT_FILENO, buf + off, (size_t)n - off);
                if (w > 0) { off += (size_t)w; continue; }
                if (w < 0 && errno == EINTR) continue;
                close(fd);
                return 0;
            }
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        break;
    }
    close(fd);
    return 0;
}

void kj_ctl_stop(void) {
    for (int i = 0; i < CTL_MAX_CLIENTS; i++) if (clients[i]) drop_client(clients[i]);
    if (listen_fd >= 0) {
        kj_unwatch_fd(listen_fd);
        close(listen_fd);
        listen_fd = -1;
    }
    if (ctl_path[0]) {
        unlink(ctl_path);
        ctl_path[0] = 0;
    }
}

// Client side: connect to `path`, send `req` + '\n', and buffer the full response. Return response length, -1 when there is no window, or -2 for another error.
// `limit` is the time limit for the answer in seconds, or 0 for no limit.
int64_t kj_ctl_call(const uint8_t *path, size_t path_len, const uint8_t *req, size_t req_len, uint32_t limit) {
    free(call_resp);
    call_resp = NULL;
    call_resp_len = 0;
    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    if (path_len == 0 || path_len >= sizeof addr.sun_path) return -1;
    memcpy(addr.sun_path, path, path_len);
    addr.sun_path[path_len] = 0;

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct timeval tv = {.tv_sec = limit, .tv_usec = 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    struct timeval stv = {.tv_sec = 5, .tv_usec = 0};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &stv, sizeof stv);
    if (connect(fd, (struct sockaddr *)&addr, sizeof addr) < 0 || !ctl_peer_same_uid(fd)) {
        close(fd);
        return -1;
    }
    size_t sent = 0;
    while (sent < req_len) {
        ssize_t n = send(fd, req + sent, req_len - sent, MSG_NOSIGNAL);
        if (n > 0) { sent += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        close(fd);
        return -2;
    }
    char nl = '\n';
    while (send(fd, &nl, 1, MSG_NOSIGNAL) < 0) {
        if (errno == EINTR) continue;
        close(fd);
        return -2;
    }
    shutdown(fd, SHUT_WR);

    size_t cap = 4096, len = 0;
    uint8_t *buf = malloc(cap);
    if (!buf) { close(fd); return -2; }
    while (true) {
        if (cap - len < 4096 && cap < CTL_MAX_RESP) {
            size_t next_cap = cap * 2;
            if (next_cap > CTL_MAX_RESP) next_cap = CTL_MAX_RESP;
            uint8_t *nb = realloc(buf, next_cap);
            if (!nb) { free(buf); close(fd); return -2; }
            buf = nb;
            cap = next_cap;
        }
        if (len >= CTL_MAX_RESP) {
            // Check if response actually exceeds CTL_MAX_RESP; if so, fail rather than returning truncated JSON.
            uint8_t extra = 0;
            ssize_t probe = read(fd, &extra, 1);
            if (probe > 0) { free(buf); close(fd); return -2; }
            break;
        }
        ssize_t n = read(fd, buf + len, cap - len);
        if (n > 0) { len += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { free(buf); close(fd); return -2; }
        break;
    }
    close(fd);
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) len--;
    call_resp = buf;
    call_resp_len = len;
    return (int64_t)len;
}

void kj_ctl_take(uint8_t *to, size_t room) {
    if (call_resp && room > 0) {
        size_t n = call_resp_len < room ? call_resp_len : room;
        memcpy(to, call_resp, n);
    }
    free(call_resp);
    call_resp = NULL;
    call_resp_len = 0;
}
