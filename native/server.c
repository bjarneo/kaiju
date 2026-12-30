// Multi-window server daemon (`kaiju --server`) and client (`kaiju client` / `kaijuclient`),
// plus logging and environment helpers.
#include "shim.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <syslog.h>
#include <unistd.h>

extern char **environ;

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

static char pid_file_path[256];

bool kj_print_pid(const uint8_t *target, size_t len) {
    if (len == 0 || len >= sizeof pid_file_path) return false;
    char buf[256];
    memcpy(buf, target, len);
    buf[len] = 0;
    bool all_digits = true;
    for (size_t i = 0; i < len; i++) if (!isdigit((unsigned char)buf[i])) { all_digits = false; break; }
    char pid_str[32];
    int pn = snprintf(pid_str, sizeof pid_str, "%ld\n", (long)getpid());
    if (all_digits) {
        int fd = atoi(buf);
        if (fd < 0) return false;
        ssize_t w = write(fd, pid_str, (size_t)pn);
        close(fd);
        return w == pn;
    }
    int fd = open(buf, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    ssize_t w = write(fd, pid_str, (size_t)pn);
    close(fd);
    if (w != pn) { unlink(buf); return false; }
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
    free(c);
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
            if (cap > SRV_MAX_REQ + 1) cap = SRV_MAX_REQ + 1;
            if (c->in_len >= SRV_MAX_REQ) { srv_drop(c); return; }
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
    if (len == 0) { srv_drop(c); return; }
    c->dispatched = true;
    kj_push((KjEvent){.kind = EV_SERVER_REQ, .a = c->id}, c->in, len);
    free(c->in);
    c->in = NULL;
    c->in_len = c->in_cap = 0;
}

static void srv_on_accept(int fd, void *data) {
    (void)data;
    while (true) {
        int cfd = accept4(fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (cfd < 0) { if (errno == EINTR) continue; return; }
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
    int n;
    if (rt && *rt && wl && *wl) n = snprintf(out, room, "%s/kaiju-%s.sock", rt, wl);
    else if (rt && *rt) n = snprintf(out, room, "%s/kaiju.sock", rt);
    else n = snprintf(out, room, "/tmp/kaiju.sock");
    return n > 0 && (size_t)n < room;
}

bool kj_server_start(const uint8_t *path, size_t path_len, int32_t inherited_fd, uint8_t *out, size_t room, size_t *out_len) {
    *out_len = 0;
    if (srv_fd >= 0) return true;
    // Check systemd LISTEN_FDS if no explicit path/fd was provided.
    if (inherited_fd < 0 && path_len == 0) {
        const char *lf = getenv("LISTEN_FDS");
        const char *lp = getenv("LISTEN_PID");
        if (lf && atoi(lf) >= 1 && (!lp || (pid_t)atol(lp) == getpid())) inherited_fd = 3;
    }
    if (inherited_fd >= 0) {
        fcntl(inherited_fd, F_SETFL, fcntl(inherited_fd, F_GETFL) | O_NONBLOCK);
        fcntl(inherited_fd, F_SETFD, fcntl(inherited_fd, F_GETFD) | FD_CLOEXEC);
        srv_fd = inherited_fd;
        srv_inherited = true;
        srv_path[0] = 0;
        kj_watch_fd(srv_fd, srv_on_accept, NULL);
        int n = snprintf((char *)out, room, "fd:%d", inherited_fd);
        *out_len = n > 0 ? ((size_t)n < room ? (size_t)n : room - 1) : 0;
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
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    unlink(addr.sun_path);
    mode_t old_mask = umask(0177);
    int ok = bind(fd, (struct sockaddr *)&addr, sizeof addr);
    umask(old_mask);
    if (ok < 0 || listen(fd, 32) < 0) { close(fd); unlink(addr.sun_path); return false; }
    chmod(addr.sun_path, 0600);
    srv_fd = fd;
    srv_inherited = false;
    size_t len = strlen(addr.sun_path);
    memcpy(srv_path, addr.sun_path, len + 1);
    kj_watch_fd(srv_fd, srv_on_accept, NULL);
    size_t copy = len < room ? len : room;
    memcpy(out, srv_path, copy);
    *out_len = copy;
    return true;
}

void kj_server_reply(uint32_t client_id, const uint8_t *data, size_t len, bool close_after) {
    SrvClient *c = NULL;
    for (int i = 0; i < SRV_MAX_CLIENTS; i++) if (srv_clients[i] && srv_clients[i]->id == client_id) { c = srv_clients[i]; break; }
    if (!c) return;
    if (len > 0) {
        char *buf = malloc(len + 1);
        if (buf) {
            memcpy(buf, data, len);
            buf[len] = '\n';
            size_t sent = 0;
            while (sent < len + 1) {
                ssize_t n = send(c->fd, buf + sent, len + 1 - sent, MSG_NOSIGNAL);
                if (n > 0) { sent += (size_t)n; continue; }
                if (n < 0 && errno == EINTR) continue;
                break;
            }
            free(buf);
        }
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
    if (connect(fd, (struct sockaddr *)&addr, sizeof addr) < 0) { close(fd); return -1; }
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
        char candidates[3][108];
        int count = 0;
        if (rt && *rt && wl && *wl) { snprintf(candidates[count++], 108, "%s/kaiju-%s.sock", rt, wl); }
        if (rt && *rt) { snprintf(candidates[count++], 108, "%s/kaiju.sock", rt); }
        snprintf(candidates[count++], 108, "/tmp/kaiju.sock");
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
    char buf[512];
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
            ssize_t n = read(fd, buf + len, sizeof buf - 1 - len);
            if (n > 0) {
                len += (size_t)n;
                buf[len] = 0;
                char *end = strchr(buf, '\n');
                if (end) {
                    *end = 0;
                    close(fd);
                    if (!strncmp(buf, "exit:", 5)) return atoi(buf + 5);
                    if (!strcmp(buf, "ok")) return 0;
                    if (!strncmp(buf, "err:", 4)) { fprintf(stderr, "kaiju client: %s\n", buf + 4); return 230; }
                    return 230;
                }
            } else if (n == 0) {
                close(fd);
                return no_wait ? 0 : 230;
            } else if (errno != EINTR) {
                close(fd);
                return 220;
            }
        }
    }
}
