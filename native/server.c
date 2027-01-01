// Multi-window server daemon (`kaiju --server`) and client (`kaiju client` / `kaijuclient`),
// plus logging and environment helpers.
#include "shim.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <syslog.h>
#include <unistd.h>

extern char **environ;

// Parse a decimal integer strictly without calling strtol/atoi (avoids UB and GLIBC_2.38 __isoc23_strtol).
static bool parse_i64(const char *s, int64_t *out) {
    if (!s || !*s) return false;
    bool neg = false;
    if (*s == '-') { neg = true; s++; }
    if (!isdigit((unsigned char)*s)) return false;
    uint64_t v = 0;
    while (isdigit((unsigned char)*s)) {
        uint64_t d = (uint64_t)(*s - '0');
        if (v > ((uint64_t)INT64_MAX - d) / 10) return false;
        v = v * 10 + d;
        s++;
    }
    if (*s != 0) return false;
    *out = neg ? -(int64_t)v : (int64_t)v;
    return true;
}

static bool write_all(int fd, const char *buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t w = write(fd, buf + off, len - off);
        if (w > 0) { off += (size_t)w; continue; }
        if (w < 0 && errno == EINTR) continue;
        return false;
    }
    return true;
}

// Verify a directory exists, is not a symlink, is owned by this user, and has mode 0700.
static bool ensure_owned_dir_0700(const char *dir) {
    if (!dir || !*dir) return false;
    if (mkdir(dir, 0700) < 0 && errno != EEXIST) return false;
    struct stat st;
    if (lstat(dir, &st) < 0) return false;
    if (!S_ISDIR(st.st_mode) || st.st_uid != getuid()) return false;
    if ((st.st_mode & 0777) != 0700 && chmod(dir, 0700) < 0) return false;
    return true;
}

// Verify the Unix socket peer belongs to the same UID as this process.
static bool peer_same_uid(int fd) {
    struct ucred cred = {.pid = -1, .uid = (uid_t)-1, .gid = (gid_t)-1};
    socklen_t len = sizeof cred;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) < 0) return false;
    return cred.uid == getuid();
}

// Copy WAYLAND_DISPLAY with '/' replaced by '_' so paths inside WAYLAND_DISPLAY never break socket paths.
static void sanitize_wl(const char *wl, char *out, size_t room) {
    size_t i = 0;
    for (; wl && wl[i] && i + 1 < room; i++) {
        char ch = wl[i];
        out[i] = (ch == '/' || ch == '\\') ? '_' : ch;
    }
    out[i] = 0;
}

// Probe whether a Unix socket path already has a live listener.
static bool socket_is_live(const char *path) {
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

// ---- Logging ----

static int log_level = 1;      // 0=info, 1=warning, 2=error, 3=none
static int log_colorize = 2;   // 0=never, 1=always, 2=auto
static bool log_syslog = false;

void kj_log_config(int32_t level, int32_t colorize, bool use_syslog) {
    log_level = level;
    log_colorize = colorize;
    if (use_syslog && !log_syslog) {
        openlog("kaiju", LOG_PID, LOG_USER);
        log_syslog = true;
    } else if (!use_syslog && log_syslog) {
        closelog();
        log_syslog = false;
    }
}

void kj_log_msg(int level, const char *msg, size_t len) {
    if (level < log_level || log_level >= 3) return;
    static const char *tag[] = {"info", "warn", "err"};
    static const char *col[] = {"\x1b[36m", "\x1b[33m", "\x1b[31m"};
    static const int prio[] = {LOG_INFO, LOG_WARNING, LOG_ERR};
    int idx = level < 0 ? 0 : (level > 2 ? 2 : level);
    bool color = log_colorize == 1 || (log_colorize == 2 && isatty(STDERR_FILENO));
    if (color) fprintf(stderr, "%s%s:\x1b[0m %.*s\n", col[idx], tag[idx], (int)len, msg);
    else fprintf(stderr, "%s: %.*s\n", tag[idx], (int)len, msg);
    if (log_syslog) syslog(prio[idx], "%.*s", (int)len, msg);
}

void kj_log(int32_t level, const uint8_t *msg, size_t len) { kj_log_msg(level, (const char *)msg, len); }

// ---- PID file / FD ----

static char pid_file_path[4096];

bool kj_print_pid(const uint8_t *target, size_t len) {
    if (len == 0 || len >= sizeof pid_file_path) return false;
    char buf[4096];
    memcpy(buf, target, len);
    buf[len] = 0;
    bool all_digits = true;
    for (size_t i = 0; i < len; i++) if (!isdigit((unsigned char)buf[i])) { all_digits = false; break; }
    char pid_str[32];
    int pn = snprintf(pid_str, sizeof pid_str, "%ld\n", (long)getpid());
    if (pn <= 0) return false;
    if (all_digits) {
        int64_t fdv = -1;
        if (!parse_i64(buf, &fdv) || fdv < 0 || fdv > INT_MAX) return false;
        int fd = (int)fdv;
        if (fcntl(fd, F_GETFD) < 0) return false;
        bool ok = write_all(fd, pid_str, (size_t)pn);
        // Never close stdin/stdout/stderr if the user asked for --print-pid=1 or 2.
        if (fd > STDERR_FILENO) close(fd);
        return ok;
    }
    int fd = open(buf, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    bool ok = write_all(fd, pid_str, (size_t)pn);
    if (close(fd) != 0) ok = false;
    if (!ok) { unlink(buf); return false; }
    memcpy(pid_file_path, buf, len + 1);
    return true;
}

// ---- Environment dump & argv0 check ----

size_t kj_env_dump(uint8_t *to, size_t room) {
    if (!environ || room == 0) return 0;
    size_t at = 0;
    for (char **e = environ; *e; e++) {
        size_t n = strlen(*e) + 1;
        if (at + n > room) break;
        memcpy(to + at, *e, n);
        at += n;
    }
    return at;
}

bool kj_is_client_name(void) {
    extern const char *__progname;
    if (!__progname) return false;
    return !strcmp(__progname, "kaijuclient") || !strcmp(__progname, "kaiju-client");
}

// ---- Server socket ----

#define SRV_MAX_CLIENTS 64
#define SRV_MAX_REQ (1u << 20)

typedef struct {
    int fd;
    uint32_t id;
    char *in;
    size_t in_len, in_cap;
    char *out;
    size_t out_len, out_at;
    bool close_after;
    bool dispatched;
} SrvClient;

static int srv_fd = -1;
static bool srv_inherited = false;
static char srv_path[108];
static SrvClient *srv_clients[SRV_MAX_CLIENTS];
static uint32_t srv_next_id = 1;

static void srv_drop(SrvClient *c) {
    if (!c) return;
    if (c->fd >= 0) { kj_unwatch_fd(c->fd); close(c->fd); }
    for (int i = 0; i < SRV_MAX_CLIENTS; i++) if (srv_clients[i] == c) { srv_clients[i] = NULL; break; }
    free(c->in);
    free(c->out);
    free(c);
}

static void srv_on_client(int fd, void *data);

static void srv_on_write(int fd, void *data) {
    SrvClient *c = data;
    while (c->out_at < c->out_len) {
        ssize_t n = send(fd, c->out + c->out_at, c->out_len - c->out_at, MSG_NOSIGNAL);
        if (n > 0) { c->out_at += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) return;
        srv_drop(c);
        return;
    }
    free(c->out);
    c->out = NULL;
    c->out_len = c->out_at = 0;
    if (c->close_after) {
        srv_drop(c);
    } else {
        kj_unwatch_fd(fd);
        kj_watch_fd(fd, srv_on_client, c);
    }
}

static void srv_on_client(int fd, void *data) {
    SrvClient *c = data;
    if (c->dispatched) {
        // After the launch request, connected waiting clients may send 1-byte signal codes ('1'=USR1, '2'=USR2).
        char sigs[16];
        ssize_t n = read(fd, sigs, sizeof sigs);
        if (n > 0) {
            for (ssize_t i = 0; i < n; i++) {
                if (sigs[i] == '1') kj_push((KjEvent){.kind = EV_SERVER_SIG, .a = c->id, .b = 1}, NULL, 0);
                else if (sigs[i] == '2') kj_push((KjEvent){.kind = EV_SERVER_SIG, .a = c->id, .b = 2}, NULL, 0);
            }
            return;
        }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        srv_drop(c);
        return;
    }
    bool eof = false;
    while (true) {
        if (c->in_cap - c->in_len < 4096) {
            size_t cap = c->in_cap ? c->in_cap * 2 : 4096;
            if (cap > SRV_MAX_REQ + 2) cap = SRV_MAX_REQ + 2;
            if (c->in_len >= SRV_MAX_REQ + 1) { srv_drop(c); return; }
            char *next = realloc(c->in, cap);
            if (!next) { srv_drop(c); return; }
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
    if (len == 0 || len > SRV_MAX_REQ) { srv_drop(c); return; }
    c->dispatched = true;
    kj_push((KjEvent){.kind = EV_SERVER_REQ, .a = c->id}, c->in, len);
    // Preserve any coalesced 1-byte signal codes sent immediately after '\n'.
    if (nl) {
        size_t after = (size_t)(nl - c->in) + 1;
        for (size_t i = after; i < c->in_len; i++) {
            if (c->in[i] == '1') kj_push((KjEvent){.kind = EV_SERVER_SIG, .a = c->id, .b = 1}, NULL, 0);
            else if (c->in[i] == '2') kj_push((KjEvent){.kind = EV_SERVER_SIG, .a = c->id, .b = 2}, NULL, 0);
        }
    }
    free(c->in);
    c->in = NULL;
    c->in_len = c->in_cap = 0;
}

static void srv_on_accept(int fd, void *data) {
    (void)data;
    while (true) {
        int cfd = accept4(fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (cfd < 0) { if (errno == EINTR) continue; return; }
        if (!peer_same_uid(cfd)) { close(cfd); continue; }
        int slot = -1;
        for (int i = 0; i < SRV_MAX_CLIENTS; i++) if (!srv_clients[i]) { slot = i; break; }
        if (slot < 0) { close(cfd); continue; }
        SrvClient *c = calloc(1, sizeof *c);
        if (!c) { close(cfd); continue; }
        c->fd = cfd;
        c->id = srv_next_id++;
        if (c->id == 0) c->id = srv_next_id++;
        srv_clients[slot] = c;
        kj_watch_fd(cfd, srv_on_client, c);
    }
}

static bool default_server_socket(char *out, size_t room) {
    const char *rt = getenv("XDG_RUNTIME_DIR");
    const char *wl = getenv("WAYLAND_DISPLAY");
    char safe_wl[64] = {0};
    if (wl && *wl) sanitize_wl(wl, safe_wl, sizeof safe_wl);
    int n;
    if (rt && *rt && safe_wl[0]) {
        n = snprintf(out, room, "%s/kaiju-%s.sock", rt, safe_wl);
    } else if (rt && *rt) {
        n = snprintf(out, room, "%s/kaiju.sock", rt);
    } else {
        char dir[64];
        snprintf(dir, sizeof dir, "/tmp/kaiju-%u", (unsigned)getuid());
        if (!ensure_owned_dir_0700(dir)) return false;
        n = snprintf(out, room, "%s/kaiju.sock", dir);
    }
    return n > 0 && (size_t)n < room;
}

bool kj_server_start(const uint8_t *path, size_t path_len, int32_t inherited_fd, uint8_t *out, size_t room, size_t *out_len) {
    *out_len = 0;
    if (srv_fd >= 0) {
        size_t n = strlen(srv_path);
        if (n > room) n = room;
        if (n > 0) memcpy(out, srv_path, n);
        *out_len = n;
        return true;
    }
    // Check systemd LISTEN_FDS if no explicit path/fd was provided.
    if (inherited_fd < 0 && path_len == 0) {
        const char *lf = getenv("LISTEN_FDS");
        const char *lp = getenv("LISTEN_PID");
        int64_t lfn = 0, lpn = 0;
        if (lf && parse_i64(lf, &lfn) && lfn >= 1 && (!lp || (parse_i64(lp, &lpn) && (pid_t)lpn == getpid()))) {
            inherited_fd = 3;
            unsetenv("LISTEN_FDS");
            unsetenv("LISTEN_PID");
        }
    }
    if (inherited_fd >= 0) {
        int fl = fcntl(inherited_fd, F_GETFL);
        int fd_fl = fcntl(inherited_fd, F_GETFD);
        if (fl < 0 || fd_fl < 0) return false;
        if (fcntl(inherited_fd, F_SETFL, fl | O_NONBLOCK) < 0) return false;
        if (fcntl(inherited_fd, F_SETFD, fd_fl | FD_CLOEXEC) < 0) return false;
        srv_fd = inherited_fd;
        srv_inherited = true;
        srv_path[0] = 0;
        kj_watch_fd(srv_fd, srv_on_accept, NULL);
        if (room > 0) {
            int n = snprintf((char *)out, room, "fd:%d", inherited_fd);
            *out_len = n > 0 ? ((size_t)n < room ? (size_t)n : room - 1) : 0;
        }
        return true;
    }
    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    if (path_len > 0) {
        if (path_len >= sizeof addr.sun_path) return false;
        memcpy(addr.sun_path, path, path_len);
        addr.sun_path[path_len] = 0;
    } else if (!default_server_socket(addr.sun_path, sizeof addr.sun_path)) {
        return false;
    }
    if (socket_is_live(addr.sun_path)) return false;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    unlink(addr.sun_path);
    int ok = bind(fd, (struct sockaddr *)&addr, sizeof addr);
    if (ok < 0 || chmod(addr.sun_path, 0600) < 0 || listen(fd, 32) < 0) {
        close(fd);
        unlink(addr.sun_path);
        return false;
    }
    srv_fd = fd;
    srv_inherited = false;
    size_t len = strlen(addr.sun_path);
    memcpy(srv_path, addr.sun_path, len + 1);
    kj_watch_fd(srv_fd, srv_on_accept, NULL);
    size_t copy = len < room ? len : room;
    if (copy > 0) memcpy(out, srv_path, copy);
    *out_len = copy;
    return true;
}

void kj_server_reply(uint32_t client_id, const uint8_t *data, size_t len, bool close_after) {
    SrvClient *c = NULL;
    for (int i = 0; i < SRV_MAX_CLIENTS; i++) if (srv_clients[i] && srv_clients[i]->id == client_id) { c = srv_clients[i]; break; }
    if (!c) return;
    if (len > 0) {
        char *buf = malloc(len + 1);
        if (!buf) { if (close_after) srv_drop(c); return; }
        memcpy(buf, data, len);
        buf[len] = '\n';
        size_t sent = 0;
        while (sent < len + 1) {
            ssize_t n = send(c->fd, buf + sent, len + 1 - sent, MSG_NOSIGNAL);
            if (n > 0) { sent += (size_t)n; continue; }
            if (n < 0 && errno == EINTR) continue;
            if (n < 0 && errno == EAGAIN) {
                free(c->out);
                c->out = buf;
                c->out_len = len + 1;
                c->out_at = sent;
                c->close_after = close_after;
                kj_unwatch_fd(c->fd);
                kj_watch_fd_events(c->fd, POLLOUT, srv_on_write, c);
                return;
            }
            free(buf);
            srv_drop(c);
            return;
        }
        free(buf);
    }
    if (close_after) srv_drop(c);
}

void kj_server_stop(void) {
    for (int i = 0; i < SRV_MAX_CLIENTS; i++) if (srv_clients[i]) srv_drop(srv_clients[i]);
    if (srv_fd >= 0) {
        kj_unwatch_fd(srv_fd);
        close(srv_fd);
        srv_fd = -1;
    }
    if (!srv_inherited && srv_path[0]) { unlink(srv_path); srv_path[0] = 0; }
    if (pid_file_path[0]) { unlink(pid_file_path); pid_file_path[0] = 0; }
}

// ---- Client side (`kaiju client`) ----

static volatile sig_atomic_t client_sig = 0;
static void on_client_sig(int s) { client_sig = s; }

static int connect_unix(const char *path) {
    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    if (!path || strlen(path) >= sizeof addr.sun_path) return -1;
    strcpy(addr.sun_path, path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct timeval stv = {.tv_sec = 5, .tv_usec = 0};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &stv, sizeof stv);
    if (connect(fd, (struct sockaddr *)&addr, sizeof addr) < 0) { close(fd); return -1; }
    if (!peer_same_uid(fd)) { close(fd); return -1; }
    return fd;
}

// Connect to server, send JSON launch request, and wait for exit status (or immediate ack if `no_wait`).
// Return exit code: 0..255 (220=client error, 230=server error).
int32_t kj_client_run(const uint8_t *sock_path, size_t sock_len, const uint8_t *req, size_t req_len, bool no_wait) {
    int fd = -1;
    if (sock_len > 0) {
        char p[108];
        if (sock_len >= sizeof p) return 220;
        memcpy(p, sock_path, sock_len);
        p[sock_len] = 0;
        fd = connect_unix(p);
    } else {
        const char *rt = getenv("XDG_RUNTIME_DIR");
        const char *wl = getenv("WAYLAND_DISPLAY");
        char safe_wl[64] = {0};
        if (wl && *wl) sanitize_wl(wl, safe_wl, sizeof safe_wl);
        char candidates[2][108];
        int count = 0;
        if (rt && *rt) {
            if (safe_wl[0]) {
                int n = snprintf(candidates[count], sizeof candidates[count], "%s/kaiju-%s.sock", rt, safe_wl);
                if (n > 0 && (size_t)n < sizeof candidates[count]) count++;
            }
            int n = snprintf(candidates[count], sizeof candidates[count], "%s/kaiju.sock", rt);
            if (n > 0 && (size_t)n < sizeof candidates[count]) count++;
        } else {
            char dir[64];
            snprintf(dir, sizeof dir, "/tmp/kaiju-%u", (unsigned)getuid());
            struct stat st;
            if (lstat(dir, &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == getuid()) {
                int n = snprintf(candidates[count], sizeof candidates[count], "%s/kaiju.sock", dir);
                if (n > 0 && (size_t)n < sizeof candidates[count]) count++;
            }
        }
        for (int i = 0; i < count && fd < 0; i++) fd = connect_unix(candidates[i]);
    }
    if (fd < 0) return 220;
    size_t sent = 0;
    while (sent < req_len) {
        ssize_t n = send(fd, req + sent, req_len - sent, MSG_NOSIGNAL);
        if (n > 0) { sent += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        close(fd);
        return 220;
    }
    char nl = '\n';
    while (send(fd, &nl, 1, MSG_NOSIGNAL) < 0) {
        if (errno == EINTR) continue;
        close(fd);
        return 220;
    }
    if (!no_wait) {
        struct sigaction sa = {0};
        sa.sa_handler = on_client_sig;
        sigaction(SIGUSR1, &sa, NULL);
        sigaction(SIGUSR2, &sa, NULL);
    }
    char buf[4096];
    size_t len = 0;
    while (true) {
        if (client_sig) {
            char b = client_sig == SIGUSR1 ? '1' : '2';
            client_sig = 0;
            if (send(fd, &b, 1, MSG_NOSIGNAL) < 0) {}
        }
        struct pollfd pfd = {fd, POLLIN, 0};
        int r = poll(&pfd, 1, 100);
        if (r < 0) {
            if (errno == EINTR) continue;
            close(fd);
            return 220;
        }
        if (r == 0) continue;
        if (pfd.revents & (POLLIN | POLLHUP)) {
            if (len >= sizeof buf - 1) {
                buf[len] = 0;
                close(fd);
                if (!strncmp(buf, "err:", 4)) fprintf(stderr, "kaiju client: %s\n", buf + 4);
                return 230;
            }
            ssize_t n = read(fd, buf + len, sizeof buf - 1 - len);
            if (n > 0) {
                len += (size_t)n;
                buf[len] = 0;
                char *end = strchr(buf, '\n');
                if (end) {
                    *end = 0;
                    close(fd);
                    if (!strncmp(buf, "exit:", 5)) {
                        int64_t code = 0;
                        return parse_i64(buf + 5, &code) ? (int32_t)code : 230;
                    }
                    if (!strcmp(buf, "ok")) return 0;
                    if (!strncmp(buf, "err:", 4)) { fprintf(stderr, "kaiju client: %s\n", buf + 4); return 230; }
                    return 230;
                }
            } else if (n == 0) {
                close(fd);
                if (len > 0 && !strncmp(buf, "err:", 4)) { fprintf(stderr, "kaiju client: %s\n", buf + 4); return 230; }
                return no_wait ? 0 : 230;
            } else if (errno != EINTR) {
                close(fd);
                return 220;
            }
        }
    }
}
