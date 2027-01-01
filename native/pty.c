// The program that runs in the terminal, files watched, external command piping,
// notification helpers, utmp, and POSIX ERE regex matching.
#include "shim.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <pwd.h>
#include <regex.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

// ---- Dedicated PTY reader thread + 4 MiB SPSC ring buffer ----

#define RING_CAP (4u << 20)
#define RING_MASK (RING_CAP - 1)
#define MAX_STREAMS 128

typedef struct {
    int pty_fd;
    int ev_fd;
    int wake_fd;
    uint8_t *buf;
    pthread_t thread;
    char *utmp_helper;
    _Alignas(64) _Atomic size_t head;
    _Atomic bool eof;
    _Atomic bool reader_sleeping;
    _Alignas(64) _Atomic size_t tail;
    _Atomic bool stop;
    bool joined;
    _Alignas(64) _Atomic bool ev_armed;
} PtyStream;

static PtyStream *streams[MAX_STREAMS];
static PtyStream *last_stream;

static PtyStream *find_stream(int32_t fd) {
    if (fd < 0) return NULL;
    if (last_stream && last_stream->pty_fd == fd) return last_stream;
    for (int i = 0; i < MAX_STREAMS; i++) {
        if (streams[i] && streams[i]->pty_fd == fd) {
            last_stream = streams[i];
            return streams[i];
        }
    }
    return NULL;
}

static char cached_utmp_path[256];
static int cached_utmp_ok = -1;

static void run_utmp(const char *helper, int master_fd, bool add) {
    if (!helper || !*helper || !strcmp(helper, "none")) return;
    if (strcmp(cached_utmp_path, helper) != 0) {
        size_t l = strlen(helper);
        if (l < sizeof cached_utmp_path) memcpy(cached_utmp_path, helper, l + 1);
        cached_utmp_ok = (access(helper, X_OK) == 0) ? 1 : 0;
    }
    if (cached_utmp_ok != 1) return;
    const char *wl = add ? getenv("WAYLAND_DISPLAY") : NULL;
    char host_buf[128] = "";
    if (wl && *wl) {
        size_t hl = strlen(wl);
        if (hl >= sizeof host_buf) hl = sizeof host_buf - 1;
        memcpy(host_buf, wl, hl);
        host_buf[hl] = 0;
    }
    int dup_fd = dup(master_fd);
    if (dup_fd < 0) return;
    pid_t pid = fork();
    if (pid == 0) {
        pid_t gc = fork();
        if (gc == 0) {
            dup2(dup_fd, STDIN_FILENO);
            if (dup_fd > 2) close(dup_fd);
            int null_fd = open("/dev/null", O_RDWR);
            if (null_fd >= 0) { dup2(null_fd, STDOUT_FILENO); dup2(null_fd, STDERR_FILENO); if (null_fd > 2) close(null_fd); }
            sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);
            if (add) execl(helper, helper, "add", host_buf, (char *)NULL);
            else execl(helper, helper, "del", (char *)NULL);
            _exit(127);
        }
        _exit(0);
    }
    close(dup_fd);
    if (pid > 0) while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
}

static void *pty_reader_thread(void *arg) {
    PtyStream *s = arg;
    struct pollfd pfds[2] = {{s->pty_fd, POLLIN, 0}, {s->wake_fd, POLLIN, 0}};
    while (!atomic_load_explicit(&s->stop, memory_order_acquire)) {
        size_t head = atomic_load_explicit(&s->head, memory_order_relaxed);
        size_t tail = atomic_load_explicit(&s->tail, memory_order_acquire);
        size_t free_space = RING_CAP - (head - tail);
        if (free_space == 0) {
            atomic_store_explicit(&s->reader_sleeping, true, memory_order_seq_cst);
            tail = atomic_load_explicit(&s->tail, memory_order_seq_cst);
            if (RING_CAP - (head - tail) == 0 && !atomic_load_explicit(&s->stop, memory_order_acquire)) {
                struct pollfd wp = {s->wake_fd, POLLIN, 0};
                poll(&wp, 1, -1);
                uint64_t v;
                if (read(s->wake_fd, &v, sizeof v) < 0) {}
            }
            atomic_store_explicit(&s->reader_sleeping, false, memory_order_relaxed);
            continue;
        }
        bool got_any = false;
        bool closed = false;
        size_t batch = 0;
        while (free_space > 0) {
            size_t pos = head & RING_MASK;
            size_t chunk = RING_CAP - pos;
            if (chunk > free_space) chunk = free_space;
            ssize_t n = read(s->pty_fd, s->buf + pos, chunk);
            if (n > 0) {
                head += (size_t)n;
                free_space -= (size_t)n;
                batch += (size_t)n;
                got_any = true;
                if (batch >= 65536 || free_space == 0) {
                    batch = 0;
                    atomic_store_explicit(&s->head, head, memory_order_seq_cst);
                    if (!atomic_load_explicit(&s->ev_armed, memory_order_seq_cst)) {
                        if (!atomic_exchange_explicit(&s->ev_armed, true, memory_order_seq_cst)) {
                            uint64_t one = 1;
                            if (write(s->ev_fd, &one, sizeof one) < 0) {}
                        }
                    }
                }
                continue;
            }
            if (n < 0 && errno == EINTR) continue;
            if (n < 0 && errno == EAGAIN) break;
            closed = true;
            break;
        }
        if (batch > 0) {
            atomic_store_explicit(&s->head, head, memory_order_seq_cst);
            if (!atomic_load_explicit(&s->ev_armed, memory_order_seq_cst)) {
                if (!atomic_exchange_explicit(&s->ev_armed, true, memory_order_seq_cst)) {
                    uint64_t one = 1;
                    if (write(s->ev_fd, &one, sizeof one) < 0) {}
                }
            }
        }
        if (closed) {
            atomic_store_explicit(&s->eof, true, memory_order_seq_cst);
            uint64_t one = 1;
            if (write(s->ev_fd, &one, sizeof one) < 0) {}
            break;
        }
        if (!got_any && free_space > 0) {
            int pr = poll(pfds, 2, -1);
            if (pr > 0 && (pfds[1].revents & POLLIN)) {
                uint64_t v;
                if (read(s->wake_fd, &v, sizeof v) < 0) {}
            }
            if (pr > 0 && (pfds[0].revents & (POLLHUP | POLLERR | POLLNVAL)) && !(pfds[0].revents & POLLIN)) {
                atomic_store_explicit(&s->eof, true, memory_order_seq_cst);
                uint64_t one = 1;
                if (write(s->ev_fd, &one, sizeof one) < 0) {}
                break;
            }
        }
    }
    return NULL;
}

static PtyStream *start_stream(int master, const char *utmp_helper) {
    int slot = -1;
    for (int i = 0; i < MAX_STREAMS; i++) if (!streams[i]) { slot = i; break; }
    if (slot < 0) return NULL;

    int ev_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    int wake_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    uint8_t *buf = mmap(NULL, RING_CAP, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (ev_fd < 0 || wake_fd < 0 || buf == MAP_FAILED) {
        if (ev_fd >= 0) close(ev_fd);
        if (wake_fd >= 0) close(wake_fd);
        if (buf != MAP_FAILED) munmap(buf, RING_CAP);
        return NULL;
    }
    PtyStream *s = NULL;
    if (posix_memalign((void **)&s, 64, sizeof *s) != 0 || !s) {
        close(ev_fd); close(wake_fd); munmap(buf, RING_CAP);
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->pty_fd = master;
    s->ev_fd = ev_fd;
    s->wake_fd = wake_fd;
    s->buf = buf;
    if (utmp_helper && *utmp_helper && strcmp(utmp_helper, "none")) s->utmp_helper = strdup(utmp_helper);
    if (pthread_create(&s->thread, NULL, pty_reader_thread, s) != 0) {
        close(ev_fd); close(wake_fd); munmap(buf, RING_CAP); free(s->utmp_helper); free(s);
        return NULL;
    }
    streams[slot] = s;
    last_stream = s;
    return s;
}

extern char **environ;

// Build a child `envp` vector BEFORE `fork()` so the child performs zero async-signal-unsafe calls.
typedef struct {
    char **items;
    size_t len, cap;
} EnvList;

static bool env_reserve(EnvList *e, size_t need) {
    if (e->cap >= need) return true;
    size_t cap = e->cap ? e->cap * 2 : 64;
    while (cap < need) cap *= 2;
    char **next = realloc(e->items, cap * sizeof *next);
    if (!next) return false;
    e->items = next;
    e->cap = cap;
    return true;
}

static void env_free(EnvList *e) {
    if (!e || !e->items) return;
    for (size_t i = 0; i < e->len; i++) free(e->items[i]);
    free(e->items);
    e->items = NULL;
    e->len = e->cap = 0;
}

static void env_unset_n(EnvList *e, const char *key, size_t klen) {
    for (size_t i = 0; i < e->len; ) {
        if (strncmp(e->items[i], key, klen) == 0 && e->items[i][klen] == '=') {
            free(e->items[i]);
            e->items[i] = e->items[--e->len];
        } else {
            i++;
        }
    }
}

static void env_set_n(EnvList *e, const char *key, size_t klen, const char *val, size_t vlen) {
    if (klen == 0) return;
    char *entry = malloc(klen + 1 + vlen + 1);
    if (!entry) return;
    memcpy(entry, key, klen);
    entry[klen] = '=';
    if (vlen) memcpy(entry + klen + 1, val, vlen);
    entry[klen + 1 + vlen] = 0;
    for (size_t i = 0; i < e->len; i++) {
        if (strncmp(e->items[i], key, klen) == 0 && e->items[i][klen] == '=') {
            free(e->items[i]);
            e->items[i] = entry;
            return;
        }
    }
    if (!env_reserve(e, e->len + 2)) { free(entry); return; }
    e->items[e->len++] = entry;
}

static void env_set(EnvList *e, const char *key, const char *val) {
    env_set_n(e, key, strlen(key), val ? val : "", val ? strlen(val) : 0);
}

static void env_unset(EnvList *e, const char *key) {
    env_unset_n(e, key, strlen(key));
}

static void env_copy_current(EnvList *e) {
    if (!environ) return;
    for (char **p = environ; *p; p++) {
        const char *eq = strchr(*p, '=');
        if (eq && eq > *p) env_set_n(e, *p, (size_t)(eq - *p), eq + 1, strlen(eq + 1));
    }
}

static char **env_finish(EnvList *e) {
    if (!env_reserve(e, e->len + 1)) return NULL;
    e->items[e->len] = NULL;
    return e->items;
}

static char **build_window_env(EnvList *e) {
    env_copy_current(e);
    const char *sock = kj_ctl_path();
    if (sock && *sock) env_set(e, "KAIJU_SOCKET", sock); else env_unset(e, "KAIJU_SOCKET");
    env_unset(e, "KAIJU_PANE");
    return env_finish(e);
}

int kj_pty_read_fd(int32_t fd) {
    PtyStream *s = find_stream(fd);
    return s ? s->ev_fd : fd;
}

bool kj_pty_has_data(int32_t fd) {
    PtyStream *s = find_stream(fd);
    if (!s) return false;
    size_t head = atomic_load_explicit(&s->head, memory_order_acquire);
    size_t tail = atomic_load_explicit(&s->tail, memory_order_relaxed);
    return head != tail;
}

static void set_size(int fd, uint32_t cols, uint32_t rows, uint32_t w, uint32_t h) {
    struct winsize ws = {.ws_col = cols, .ws_row = rows, .ws_xpixel = w, .ws_ypixel = h};
    ioctl(fd, TIOCSWINSZ, &ws);
}

// Spawn options set before calling kj_spawn.
static char spawn_term[128] = "xterm-256color";
static bool spawn_login = false;
static char spawn_utmp[256] = "";
static char spawn_existing_pty[256] = "";
static char *spawn_env_set = NULL;
static size_t spawn_env_set_len = 0;
static char *spawn_env_unset = NULL;
static size_t spawn_env_unset_len = 0;
static char *spawn_base_env = NULL;
static size_t spawn_base_env_len = 0;

void kj_spawn_config(const uint8_t *term, size_t term_len, bool login_shell,
                     const uint8_t *utmp, size_t utmp_len,
                     const uint8_t *existing_pty, size_t pty_len,
                     const uint8_t *env_set, size_t env_set_len,
                     const uint8_t *env_unset, size_t env_unset_len,
                     const uint8_t *base_env, size_t base_env_len) {
    if (term_len > 0 && term_len < sizeof spawn_term) { memcpy(spawn_term, term, term_len); spawn_term[term_len] = 0; }
    else strcpy(spawn_term, "xterm-256color");
    spawn_login = login_shell;
    if (utmp_len > 0 && utmp_len < sizeof spawn_utmp) { memcpy(spawn_utmp, utmp, utmp_len); spawn_utmp[utmp_len] = 0; }
    else spawn_utmp[0] = 0;
    if (pty_len > 0 && pty_len < sizeof spawn_existing_pty) { memcpy(spawn_existing_pty, existing_pty, pty_len); spawn_existing_pty[pty_len] = 0; }
    else spawn_existing_pty[0] = 0;
    free(spawn_env_set); spawn_env_set = NULL; spawn_env_set_len = 0;
    if (env_set_len > 0) { spawn_env_set = malloc(env_set_len); if (spawn_env_set) { memcpy(spawn_env_set, env_set, env_set_len); spawn_env_set_len = env_set_len; } }
    free(spawn_env_unset); spawn_env_unset = NULL; spawn_env_unset_len = 0;
    if (env_unset_len > 0) { spawn_env_unset = malloc(env_unset_len); if (spawn_env_unset) { memcpy(spawn_env_unset, env_unset, env_unset_len); spawn_env_unset_len = env_unset_len; } }
    free(spawn_base_env); spawn_base_env = NULL; spawn_base_env_len = 0;
    if (base_env_len > 0) { spawn_base_env = malloc(base_env_len); if (spawn_base_env) { memcpy(spawn_base_env, base_env, base_env_len); spawn_base_env_len = base_env_len; } }
}

// Start a program on a new PTY (or attach to `spawn_existing_pty`).
int32_t kj_spawn(const uint8_t *args, size_t args_len, const uint8_t *cwd, size_t cwd_len, const uint8_t *version, size_t version_len,
                 uint32_t cols, uint32_t rows, uint32_t w, uint32_t h, uint64_t pane_id, int32_t *child) {
    if (spawn_existing_pty[0]) {
        int fd = open(spawn_existing_pty, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) return -1;
        struct termios tio;
        if (!tcgetattr(fd, &tio)) {
            cfmakeraw(&tio);
            tio.c_iflag |= IUTF8;
            tcsetattr(fd, TCSANOW, &tio);
        }
        set_size(fd, cols, rows, w, h);
        *child = 0;
        start_stream(fd, NULL);
        return fd;
    }

    int master = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (master < 0) return -1;
    if (grantpt(master) || unlockpt(master)) { close(master); return -1; }
    char name[128];
    if (ptsname_r(master, name, sizeof name)) { close(master); return -1; }
    set_size(master, cols, rows, w, h);

    size_t count = 0;
    for (size_t i = 0; i < args_len; i++) count += args[i] == 0;
    if (args_len > 0 && args[args_len - 1] != 0) count++;
    char **argv = calloc(count + 2, sizeof *argv);
    char *copy = malloc(args_len + 1);
    char *dir = strndup((const char *)cwd, cwd_len);
    char *ver = strndup((const char *)version, version_len);
    if (!argv || !copy || !dir || !ver) {
        close(master); free(argv); free(copy); free(dir); free(ver); return -1;
    }
    if (args_len) memcpy(copy, args, args_len);
    copy[args_len] = 0;
    char *at = copy;
    for (size_t i = 0; i < count; i++) { argv[i] = at; at += strlen(at) + 1; }
    char *exec_path = NULL;
    char *login_argv0 = NULL;
    if (count == 0) {
        const char *shell = getenv("SHELL");
        struct passwd *pw = getpwuid(getuid());
        if (!shell || !*shell) shell = pw && pw->pw_shell && *pw->pw_shell ? pw->pw_shell : "/bin/sh";
        exec_path = strdup(shell);
        if (!exec_path) { close(master); free(argv); free(copy); free(dir); free(ver); return -1; }
        if (spawn_login) {
            const char *base = strrchr(shell, '/');
            base = base ? base + 1 : shell;
            login_argv0 = malloc(strlen(base) + 2);
            if (login_argv0) {
                login_argv0[0] = '-';
                strcpy(login_argv0 + 1, base);
                argv[0] = login_argv0;
            } else {
                argv[0] = exec_path;
            }
        } else {
            argv[0] = exec_path;
        }
    } else {
        exec_path = argv[0];
        if (spawn_login) {
            const char *base = strrchr(argv[0], '/');
            base = base ? base + 1 : argv[0];
            login_argv0 = malloc(strlen(base) + 2);
            if (login_argv0) {
                login_argv0[0] = '-';
                strcpy(login_argv0 + 1, base);
                argv[0] = login_argv0;
            }
        }
    }

    // Build complete child environment BEFORE fork() so the child does zero allocations.
    EnvList env = {0};
    if (spawn_base_env && spawn_base_env_len > 0) {
        for (size_t i = 0; i < spawn_base_env_len;) {
            const char *kv = spawn_base_env + i;
            size_t l = strnlen(kv, spawn_base_env_len - i);
            if (l > 0) {
                const char *eq = memchr(kv, '=', l);
                if (eq && eq > kv) env_set_n(&env, kv, (size_t)(eq - kv), eq + 1, l - (size_t)(eq - kv) - 1);
            }
            i += l + 1;
        }
    } else {
        env_copy_current(&env);
    }
    struct stat dst;
    bool has_dir = dir[0] && stat(dir, &dst) == 0 && S_ISDIR(dst.st_mode);
    if (has_dir) env_set(&env, "PWD", dir);
    const char *drop[] = {"VTE_VERSION", "WT_SESSION", "WINDOWID", "KITTY_WINDOW_ID", "KITTY_PID", "KITTY_LISTEN_ON", "KITTY_INSTALLATION_DIR",
                          "KITTY_PUBLIC_KEY", "GHOSTTY_RESOURCES_DIR", "GHOSTTY_BIN_DIR", "GHOSTTY_SHELL_FEATURES", "GHOSTTY_SURFACE_ID", "ALACRITTY_LOG",
                          "ALACRITTY_SOCKET", "ALACRITTY_WINDOW_ID", "WEZTERM_PANE", "WEZTERM_EXECUTABLE", "KONSOLE_VERSION", "TERMINFO",
                          "XDG_ACTIVATION_TOKEN", "DESKTOP_STARTUP_ID", "COLUMNS", "LINES"};
    for (size_t i = 0; i < sizeof drop / sizeof *drop; i++) env_unset(&env, drop[i]);
    for (size_t i = 0; i < spawn_env_unset_len;) {
        const char *k = spawn_env_unset + i;
        size_t l = strnlen(k, spawn_env_unset_len - i);
        if (l > 0) env_unset_n(&env, k, l);
        i += l + 1;
    }
    for (size_t i = 0; i < spawn_env_set_len;) {
        const char *kv = spawn_env_set + i;
        size_t l = strnlen(kv, spawn_env_set_len - i);
        if (l > 0) {
            const char *eq = memchr(kv, '=', l);
            if (eq && eq > kv) env_set_n(&env, kv, (size_t)(eq - kv), eq + 1, l - (size_t)(eq - kv) - 1);
        }
        i += l + 1;
    }
    env_set(&env, "TERM", spawn_term[0] ? spawn_term : "xterm-256color");
    env_set(&env, "COLORTERM", "truecolor");
    env_set(&env, "TERM_PROGRAM", "kaiju");
    env_set(&env, "TERM_PROGRAM_VERSION", ver);
    const char *sock = kj_ctl_path();
    if (sock && *sock) {
        env_set(&env, "KAIJU_SOCKET", sock);
        if (pane_id > 0) {
            char pbuf[32];
            snprintf(pbuf, sizeof pbuf, "%llu", (unsigned long long)pane_id);
            env_set(&env, "KAIJU_PANE", pbuf);
        } else {
            env_unset(&env, "KAIJU_PANE");
        }
    } else {
        env_unset(&env, "KAIJU_SOCKET");
        env_unset(&env, "KAIJU_PANE");
    }
    char **envp = env_finish(&env);
    if (!envp) {
        env_free(&env); close(master); if (count == 0) free(exec_path);
        free(login_argv0); free(argv); free(copy); free(dir); free(ver); return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        env_free(&env); close(master); if (count == 0) free(exec_path);
        free(login_argv0); free(argv); free(copy); free(dir); free(ver); return -1;
    }
    if (pid == 0) {
        // Strictly async-signal-safe path after fork().
        setsid();
        int slave = open(name, O_RDWR);
        if (slave < 0) _exit(126);
        ioctl(slave, TIOCSCTTY, 0);
        struct termios tio;
        if (!tcgetattr(slave, &tio)) {
            tio.c_iflag |= IUTF8;
            tcsetattr(slave, TCSANOW, &tio);
        }
        dup2(slave, 0); dup2(slave, 1); dup2(slave, 2);
        if (slave > 2) close(slave);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        for (int s = 1; s < 32; s++) if (s != SIGKILL && s != SIGSTOP) signal(s, SIG_DFL);
        if (has_dir && chdir(dir) != 0) {}
        environ = envp;
        execvp(exec_path, argv);
        const char msg1[] = "kaiju: cannot start ";
        if (write(STDERR_FILENO, msg1, sizeof msg1 - 1) < 0) {}
        if (write(STDERR_FILENO, exec_path, strlen(exec_path)) < 0) {}
        if (write(STDERR_FILENO, "\n", 1) < 0) {}
        _exit(127);
    }
    env_free(&env);
    *child = pid;
    fcntl(master, F_SETFL, fcntl(master, F_GETFL) | O_NONBLOCK);
    run_utmp(spawn_utmp, master, true);
    start_stream(master, spawn_utmp);
    if (count == 0) free(exec_path);
    free(login_argv0);
    free(argv); free(copy); free(dir); free(ver);
    return master;
}

void kj_pty_size(int32_t fd, uint32_t cols, uint32_t rows, uint32_t w, uint32_t h) { set_size(fd, cols, rows, w, h); }

int64_t kj_read(int32_t fd, uint8_t *to, size_t room) {
    PtyStream *s = find_stream(fd);
    if (!s) {
        size_t n = 0;
        while (n < room) {
            ssize_t got = read(fd, to + n, room - n);
            if (got > 0) { n += got; continue; }
            if (got < 0 && errno == EINTR) continue;
            if (got < 0 && errno == EAGAIN) break;
            return n ? (int64_t)n : -1;
        }
        return n;
    }
    size_t tail = atomic_load_explicit(&s->tail, memory_order_relaxed);
    size_t head = atomic_load_explicit(&s->head, memory_order_acquire);
    size_t avail = head - tail;
    if (avail == 0) {
        if (s->joined) {
            if (atomic_load_explicit(&s->eof, memory_order_relaxed)) return -1;
            size_t n = 0;
            while (n < room) {
                ssize_t got = read(s->pty_fd, to + n, room - n);
                if (got > 0) { n += (size_t)got; continue; }
                if (got < 0 && errno == EINTR) continue;
                if (got < 0 && errno == EAGAIN) break;
                atomic_store_explicit(&s->eof, true, memory_order_relaxed);
                return n ? (int64_t)n : -1;
            }
            return (int64_t)n;
        }
        uint64_t v;
        if (read(s->ev_fd, &v, sizeof v) < 0) {}
        atomic_store_explicit(&s->ev_armed, false, memory_order_seq_cst);
        head = atomic_load_explicit(&s->head, memory_order_seq_cst);
        avail = head - tail;
        if (avail == 0) return atomic_load_explicit(&s->eof, memory_order_acquire) ? -1 : 0;
    }
    size_t take = avail < room ? avail : room;
    size_t pos = tail & RING_MASK;
    size_t first = RING_CAP - pos;
    if (first >= take) {
        memcpy(to, s->buf + pos, take);
    } else {
        memcpy(to, s->buf + pos, first);
        memcpy(to + first, s->buf, take - first);
    }
    atomic_store_explicit(&s->tail, tail + take, memory_order_seq_cst);
    if (atomic_load_explicit(&s->reader_sleeping, memory_order_seq_cst)) {
        uint64_t one = 1;
        if (write(s->wake_fd, &one, sizeof one) < 0) {}
    }
    return (int64_t)take;
}

int64_t kj_write(int32_t fd, const uint8_t *from, size_t len) {
    ssize_t n = write(fd, from, len);
    if (n < 0) return errno == EAGAIN || errno == EINTR ? 0 : -1;
    return n;
}

int32_t kj_child_status(int32_t child) {
    int status;
    if (child <= 0 || waitpid(child, &status, WNOHANG) != child) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

static void stop_stream(int32_t fd) {
    PtyStream *s = NULL;
    for (int i = 0; i < MAX_STREAMS; i++) {
        if (streams[i] && streams[i]->pty_fd == fd) { s = streams[i]; streams[i] = NULL; break; }
    }
    if (s && last_stream == s) last_stream = NULL;
    if (s) {
        if (!s->joined) {
            atomic_store_explicit(&s->stop, true, memory_order_seq_cst);
            uint64_t one = 1;
            if (write(s->wake_fd, &one, sizeof one) < 0) {}
            pthread_join(s->thread, NULL);
            s->joined = true;
        }
        if (s->utmp_helper) { run_utmp(s->utmp_helper, s->pty_fd, false); free(s->utmp_helper); }
        close(s->ev_fd);
        close(s->wake_fd);
        munmap(s->buf, RING_CAP);
        free(s);
    }
}

void kj_pty_finish(int32_t fd) {
    PtyStream *s = find_stream(fd);
    if (!s || s->joined) return;
    atomic_store_explicit(&s->stop, true, memory_order_seq_cst);
    uint64_t one = 1;
    if (write(s->wake_fd, &one, sizeof one) < 0) {}
    pthread_join(s->thread, NULL);
    s->joined = true;
    size_t head = atomic_load_explicit(&s->head, memory_order_relaxed);
    size_t tail = atomic_load_explicit(&s->tail, memory_order_relaxed);
    size_t free_space = RING_CAP - (head - tail);
    bool kernel_done = false;
    while (free_space > 0) {
        size_t pos = head & RING_MASK;
        size_t chunk = RING_CAP - pos;
        if (chunk > free_space) chunk = free_space;
        ssize_t n = read(s->pty_fd, s->buf + pos, chunk);
        if (n > 0) { head += (size_t)n; free_space -= (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) break;
        kernel_done = true;
        break;
    }
    atomic_store_explicit(&s->head, head, memory_order_release);
    if (kernel_done) atomic_store_explicit(&s->eof, true, memory_order_release);
}

void kj_close_pty(int32_t fd) {
    stop_stream(fd);
    close(fd);
}

void kj_hangup(int32_t child) { if (child > 0) kill(child, SIGHUP); }

// The name of a process, as the kernel has it.
size_t kj_process_name(int32_t pid, uint8_t *to, size_t room) {
    if (pid <= 0) return 0;
    char path[64];
    snprintf(path, sizeof path, "/proc/%d/comm", pid);
    int f = open(path, O_RDONLY | O_CLOEXEC);
    if (f < 0) return 0;
    ssize_t n = read(f, to, room);
    close(f);
    while (n > 0 && (to[n - 1] == '\n' || to[n - 1] == '\0')) n--;
    return n > 0 ? (size_t)n : 0;
}

// The process group that reads the keys of a terminal, or 0.
int32_t kj_front_group(int32_t fd) {
    pid_t group = tcgetpgrp(fd);
    return group > 0 ? group : 0;
}

size_t kj_foreground(int32_t fd, int32_t child, uint8_t *to, size_t room) {
    int32_t group = kj_front_group(fd);
    return group == child ? 0 : kj_process_name(group, to, room);
}

size_t kj_folder(int32_t fd, int32_t child, uint8_t *to, size_t room) {
    pid_t group = tcgetpgrp(fd);
    char path[64];
    snprintf(path, sizeof path, "/proc/%d/cwd", group > 0 ? group : child);
    ssize_t n = readlink(path, (char *)to, room);
    if (n < 0 && child > 0) { snprintf(path, sizeof path, "/proc/%d/cwd", child); n = readlink(path, (char *)to, room); }
    return n > 0 ? n : 0;
}

// The session of the last program that started outside a pane.
static pid_t last_session;
int32_t kj_last_session(void) { return last_session; }

bool kj_launch(const uint8_t *args, size_t len, const uint8_t *cwd, size_t cwd_len) {
    char *copy = malloc(len + 1), *dir = strndup((const char *)cwd, cwd_len);
    if (!copy || !dir) { free(copy); free(dir); return false; }
    if (len) memcpy(copy, args, len);
    copy[len] = 0;
    size_t n = 0;
    for (char *at = copy; at < copy + len; at += strlen(at) + 1) n++;
    if (!n) { free(copy); free(dir); return false; }
    char **argv = calloc(n + 1, sizeof *argv);
    if (!argv) { free(copy); free(dir); return false; }
    size_t k = 0;
    for (char *at = copy; at < copy + len; at += strlen(at) + 1) argv[k++] = at;
    EnvList env = {0};
    char **envp = build_window_env(&env);
    if (!envp) { env_free(&env); free(argv); free(copy); free(dir); return false; }
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        if (fork()) _exit(0);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        signal(SIGPIPE, SIG_DFL);
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) { dup2(null, 0); dup2(null, 1); dup2(null, 2); if (null > 2) close(null); }
        if (dir[0] && chdir(dir)) {}
        environ = envp;
        execvp(argv[0], argv);
        _exit(127);
    }
    if (pid > 0) while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
    last_session = pid;
    env_free(&env); free(argv); free(copy); free(dir);
    return pid > 0;
}

// Launch an external command and pipe `input` asynchronously to its stdin.
bool kj_pipe_cmd(const uint8_t *args, size_t len, const uint8_t *cwd, size_t cwd_len, const uint8_t *input, size_t input_len) {
    char *copy = malloc(len + 1), *dir = strndup((const char *)cwd, cwd_len);
    if (!copy || !dir) { free(copy); free(dir); return false; }
    if (len) memcpy(copy, args, len);
    copy[len] = 0;
    size_t n = 0;
    for (char *at = copy; at < copy + len; at += strlen(at) + 1) n++;
    if (!n) { free(copy); free(dir); return false; }
    char **argv = calloc(n + 1, sizeof *argv);
    if (!argv) { free(copy); free(dir); return false; }
    size_t k = 0;
    for (char *at = copy; at < copy + len; at += strlen(at) + 1) argv[k++] = at;
    EnvList env = {0};
    char **envp = build_window_env(&env);
    if (!envp) { env_free(&env); free(argv); free(copy); free(dir); return false; }
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        if (fork()) _exit(0);
        sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);
        signal(SIGPIPE, SIG_IGN);
        int p[2];
        if (pipe(p) < 0) _exit(127);
        pid_t cmd_pid = fork();
        if (cmd_pid == 0) {
            close(p[1]);
            dup2(p[0], 0);
            close(p[0]);
            int null = open("/dev/null", O_RDWR);
            if (null >= 0) { dup2(null, 1); dup2(null, 2); if (null > 2) close(null); }
            signal(SIGPIPE, SIG_DFL);
            if (dir[0] && chdir(dir)) {}
            environ = envp;
            execvp(argv[0], argv);
            _exit(127);
        }
        close(p[0]);
        size_t sent = 0;
        while (sent < input_len) {
            ssize_t w = write(p[1], input + sent, input_len - sent);
            if (w > 0) { sent += (size_t)w; continue; }
            if (w < 0 && errno == EINTR) continue;
            break;
        }
        close(p[1]);
        _exit(0);
    }
    if (pid > 0) while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
    last_session = pid;
    env_free(&env); free(argv); free(copy); free(dir);
    return pid > 0;
}

// ---- Notification helper watcher (for OSC 99 / 777 / 9 / bell) ----

#define MAX_NOTIFIES 32
#define MAX_DEAD_NOTIFIES 64

typedef struct {
    uint32_t id;
    uint32_t win;
    pid_t pid;
    int fd;
    char *buf;
    size_t len, cap;
} NotifyProc;

static NotifyProc *notifies[MAX_NOTIFIES];
static pid_t dead_notifies[MAX_DEAD_NOTIFIES];

void kj_reap_notifies(void) {
    for (int i = 0; i < MAX_DEAD_NOTIFIES; i++) {
        if (dead_notifies[i] > 0) {
            pid_t r = waitpid(dead_notifies[i], NULL, WNOHANG);
            if (r > 0 || (r < 0 && errno == ECHILD)) dead_notifies[i] = 0;
        }
    }
}

static void drop_notify(NotifyProc *np, bool kill_proc) {
    if (!np) return;
    if (np->fd >= 0) { kj_unwatch_fd(np->fd); close(np->fd); }
    if (np->pid > 0) {
        if (kill_proc) kill(np->pid, SIGTERM);
        pid_t r = waitpid(np->pid, NULL, WNOHANG);
        if (r == 0) {
            for (int i = 0; i < MAX_DEAD_NOTIFIES; i++) {
                if (dead_notifies[i] == 0) { dead_notifies[i] = np->pid; break; }
            }
        }
    }
    for (int i = 0; i < MAX_NOTIFIES; i++) if (notifies[i] == np) { notifies[i] = NULL; break; }
    free(np->buf);
    free(np);
}

static void on_notify_read(int fd, void *data) {
    NotifyProc *np = data;
    bool eof = false, overflow = false;
    while (true) {
        if (np->cap - np->len < 512) {
            size_t cap = np->cap ? np->cap * 2 : 1024;
            if (cap > 65536) { eof = true; overflow = true; break; }
            char *next = realloc(np->buf, cap);
            if (!next) { eof = true; overflow = true; break; }
            np->buf = next;
            np->cap = cap;
        }
        ssize_t n = read(fd, np->buf + np->len, np->cap - np->len);
        if (n > 0) { np->len += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) break;
        eof = true;
        break;
    }
    // Emit each complete line as EV_NOTIFY_OUT (b=0).
    while (np->len > 0) {
        char *nl = memchr(np->buf, '\n', np->len);
        if (!nl && !eof) break;
        size_t l = nl ? (size_t)(nl - np->buf) : np->len;
        size_t clean = l;
        while (clean > 0 && np->buf[clean - 1] == '\r') clean--;
        if (clean > 0) kj_push((KjEvent){.kind = EV_NOTIFY_OUT, .win = np->win, .a = np->id, .b = 0}, np->buf, clean);
        size_t adv = nl ? l + 1 : l;
        memmove(np->buf, np->buf + adv, np->len - adv);
        np->len -= adv;
    }
    if (eof) {
        kj_push((KjEvent){.kind = EV_NOTIFY_OUT, .win = np->win, .a = np->id, .b = 1}, NULL, 0);
        drop_notify(np, overflow);
    }
}

bool kj_notify_spawn(uint32_t win, uint32_t id, const uint8_t *args, size_t len) {
    kj_reap_notifies();
    int slot = -1;
    for (int i = 0; i < MAX_NOTIFIES; i++) if (!notifies[i]) { slot = i; break; }
    if (slot < 0) return false;
    char *copy = malloc(len + 1);
    if (!copy) return false;
    if (len) memcpy(copy, args, len);
    copy[len] = 0;
    size_t n = 0;
    for (char *at = copy; at < copy + len; at += strlen(at) + 1) n++;
    if (!n) { free(copy); return false; }
    char **argv = calloc(n + 1, sizeof *argv);
    if (!argv) { free(copy); return false; }
    size_t k = 0;
    for (char *at = copy; at < copy + len; at += strlen(at) + 1) argv[k++] = at;
    EnvList env = {0};
    char **envp = build_window_env(&env);
    if (!envp) { env_free(&env); free(argv); free(copy); return false; }
    int p[2];
    if (pipe2(p, O_CLOEXEC) < 0) { env_free(&env); free(argv); free(copy); return false; }
    pid_t pid = fork();
    if (pid < 0) { close(p[0]); close(p[1]); env_free(&env); free(argv); free(copy); return false; }
    if (pid == 0) {
        close(p[0]);
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) { dup2(null, 0); dup2(null, 2); if (null > 2) close(null); }
        dup2(p[1], 1);
        close(p[1]);
        sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);
        signal(SIGPIPE, SIG_DFL);
        environ = envp;
        execvp(argv[0], argv);
        _exit(127);
    }
    close(p[1]);
    env_free(&env); free(argv); free(copy);
    fcntl(p[0], F_SETFL, O_NONBLOCK);
    NotifyProc *np = calloc(1, sizeof *np);
    if (!np) { close(p[0]); kill(pid, SIGTERM); waitpid(pid, NULL, WNOHANG); return false; }
    np->id = id;
    np->win = win;
    np->pid = pid;
    np->fd = p[0];
    notifies[slot] = np;
    kj_watch_fd(p[0], on_notify_read, np);
    return true;
}

void kj_notify_kill(uint32_t id) {
    for (int i = 0; i < MAX_NOTIFIES; i++) {
        if (notifies[i] && notifies[i]->id == id) {
            if (notifies[i]->pid > 0) kill(notifies[i]->pid, SIGINT);
            return;
        }
    }
}

// ---- POSIX Extended Regular Expression matcher (with small compiled regex cache) ----

#define REGEX_CACHE_MAX 8

typedef struct {
    char *pat;
    size_t pat_len;
    regex_t re;
    bool used;
} RegexCacheEntry;

static RegexCacheEntry regex_cache[REGEX_CACHE_MAX];
static size_t regex_cache_next;

static regex_t *get_compiled_regex(const uint8_t *pattern, size_t pat_len) {
    if (!pattern || pat_len == 0 || memchr(pattern, 0, pat_len) != NULL) return NULL;
    for (size_t i = 0; i < REGEX_CACHE_MAX; i++) {
        if (regex_cache[i].used && regex_cache[i].pat_len == pat_len && !memcmp(regex_cache[i].pat, pattern, pat_len)) {
            return &regex_cache[i].re;
        }
    }
    char *pat = malloc(pat_len + 1);
    if (!pat) return NULL;
    memcpy(pat, pattern, pat_len);
    pat[pat_len] = 0;
    regex_t re;
    if (regcomp(&re, pat, REG_EXTENDED) != 0) { free(pat); return NULL; }
    size_t slot = regex_cache_next;
    regex_cache_next = (regex_cache_next + 1) % REGEX_CACHE_MAX;
    if (regex_cache[slot].used) {
        regfree(&regex_cache[slot].re);
        free(regex_cache[slot].pat);
    }
    regex_cache[slot].pat = pat;
    regex_cache[slot].pat_len = pat_len;
    regex_cache[slot].re = re;
    regex_cache[slot].used = true;
    return &regex_cache[slot].re;
}

// Find all non-overlapping matches of POSIX ERE `pattern` in `text`.
// Writes (start_byte, end_byte) pairs to `out` (length >= max_pairs * 2).
// Uses capture group 1 if present in pattern, else group 0. Returns match count, or -1 if invalid regex.
int32_t kj_regex_find(const uint8_t *pattern, size_t pat_len, const uint8_t *text, size_t text_len, uint32_t *out, size_t max_u32) {
    if (pat_len == 0 || max_u32 < 2) return 0;
    regex_t *re = get_compiled_regex(pattern, pat_len);
    if (!re) return -1;
    char stack_txt[1024];
    char *txt = text_len < sizeof stack_txt ? stack_txt : malloc(text_len + 1);
    if (!txt) return -1;
    memcpy(txt, text, text_len);
    txt[text_len] = 0;
    int32_t count = 0;
    size_t max_matches = max_u32 / 2;
    size_t off = 0;
    regmatch_t pm[2];
    while (off < text_len && (size_t)count < max_matches) {
        if (regexec(re, txt + off, 2, pm, off > 0 ? REG_NOTBOL : 0) != 0) break;
        regmatch_t use = (re->re_nsub >= 1 && pm[1].rm_so >= 0) ? pm[1] : pm[0];
        if (pm[0].rm_eo <= pm[0].rm_so) {
            off++;
            while (off < text_len && ((uint8_t)txt[off] & 0xc0) == 0x80) off++;
            continue;
        }
        if (use.rm_eo > use.rm_so) {
            out[count * 2] = (uint32_t)(off + (size_t)use.rm_so);
            out[count * 2 + 1] = (uint32_t)(off + (size_t)use.rm_eo);
            count++;
        }
        off += (size_t)pm[0].rm_eo;
    }
    if (txt != stack_txt) free(txt);
    return count;
}

// ---- Watched folders ----

static int notify = -1;
static int fontconfig_wds[16];
static size_t fontconfig_wd_count = 0;

static void changed(int fd, void *data) {
    (void)data;
    char buf[4096] __attribute__((aligned(8)));
    bool any = false;
    bool font_changed = false;
    ssize_t n;
    while ((n = read(fd, buf, sizeof buf)) > 0) {
        any = true;
        for (ssize_t off = 0; off < n;) {
            const struct inotify_event *ev = (const struct inotify_event *)(buf + off);
            for (size_t i = 0; i < fontconfig_wd_count; i++) {
                if (ev->wd == fontconfig_wds[i]) { font_changed = true; break; }
            }
            off += (ssize_t)(sizeof(*ev) + ev->len);
        }
    }
    if (any) kj_push((KjEvent){.kind = EV_CHANGED, .a = font_changed ? 1 : 0}, NULL, 0);
}

void kj_watch(const uint8_t *path, size_t len) {
    if (notify < 0) {
        notify = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (notify < 0) return;
        kj_watch_fd(notify, changed, NULL);
    }
    char *p = strndup((const char *)path, len);
    if (!p) return;
    int wd = inotify_add_watch(notify, p, IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_DELETE | IN_ONLYDIR);
    if (wd >= 0 && strstr(p, "fontconfig")) {
        bool exists = false;
        for (size_t i = 0; i < fontconfig_wd_count; i++) if (fontconfig_wds[i] == wd) { exists = true; break; }
        if (!exists && fontconfig_wd_count < 16) fontconfig_wds[fontconfig_wd_count++] = wd;
    }
    free(p);
}

// ---- Updater & terminal CLI helpers ----

bool kj_is_tty(void) { return isatty(STDOUT_FILENO) && isatty(STDIN_FILENO); }

uint32_t kj_term_cols(void) {
    struct winsize ws = {0};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) return ws.ws_col;
    return 80;
}

void kj_sleep_ms(uint32_t ms) {
    struct timespec ts = { .tv_sec = (time_t)(ms / 1000u), .tv_nsec = (long)((ms % 1000u) * 1000000u) };
    while (nanosleep(&ts, &ts) < 0 && errno == EINTR) {}
}

size_t kj_self_exe(uint8_t *to, size_t room) {
    if (!room) return 0;
    ssize_t n = readlink("/proc/self/exe", (char *)to, room);
    return n > 0 ? (size_t)n : 0;
}

size_t kj_arch(uint8_t *to, size_t room) {
    struct utsname u;
    if (uname(&u) != 0) return 0;
    size_t n = strlen(u.machine);
    if (n > room) n = room;
    memcpy(to, u.machine, n);
    return n;
}

int64_t kj_file_size(const uint8_t *path, size_t len) {
    char *p = strndup((const char *)path, len);
    if (!p) return -1;
    struct stat st;
    int rc = stat(p, &st);
    free(p);
    return rc == 0 ? (int64_t)st.st_size : -1;
}

uint64_t kj_wall_time(void) { return (uint64_t)time(NULL); }

bool kj_can_write_dir(const uint8_t *path, size_t len) {
    char *p = strndup((const char *)path, len);
    if (!p) return false;
    bool ok = false;
    for (;;) {
        struct stat st;
        if (stat(p, &st) == 0) {
            ok = S_ISDIR(st.st_mode) && access(p, W_OK | X_OK) == 0;
            break;
        }
        char *slash = strrchr(p, '/');
        if (!slash) break;
        if (slash == p) {
            ok = access("/", W_OK | X_OK) == 0;
            break;
        }
        *slash = 0;
    }
    free(p);
    return ok;
}

int32_t kj_spawn_bg(const uint8_t *args, size_t len) {
    char *copy = malloc(len + 1);
    if (!copy) return -1;
    memcpy(copy, args, len);
    copy[len] = 0;
    char *argv[64] = {0};
    size_t n = 0;
    for (char *at = copy; at < copy + len && n < 63; at += strlen(at) + 1) argv[n++] = at;
    if (!n) { free(copy); return -1; }
    pid_t pid = fork();
    if (pid < 0) { free(copy); return -1; }
    if (pid == 0) {
        sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);
        signal(SIGPIPE, SIG_DFL);
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) { dup2(null, 0); dup2(null, 1); dup2(null, 2); if (null > 2) close(null); }
        execvp(argv[0], argv);
        _exit(127);
    }
    free(copy);
    return (int32_t)pid;
}

bool kj_atomic_install(const uint8_t *src, size_t sn, const uint8_t *dst, size_t dn, uint32_t mode) {
    char *sp = strndup((const char *)src, sn);
    char *dp = strndup((const char *)dst, dn);
    if (!sp || !dp) { free(sp); free(dp); return false; }
    size_t tcap = dn + 64;
    char *tp = malloc(tcap);
    if (!tp) { free(sp); free(dp); return false; }
    static _Atomic uint64_t install_seq = 0;
    int in_fd = open(sp, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (in_fd < 0) { free(sp); free(dp); free(tp); return false; }
    int out_fd = -1;
    for (int attempt = 0; attempt < 32; attempt++) {
        uint64_t seq = atomic_fetch_add(&install_seq, 1);
        snprintf(tp, tcap, "%s.kaiju-new.%ld.%llu", dp, (long)getpid(), (unsigned long long)seq);
        out_fd = open(tp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, (mode_t)mode);
        if (out_fd >= 0 || errno != EEXIST) break;
    }
    if (out_fd < 0) { close(in_fd); free(sp); free(dp); free(tp); return false; }
    uint8_t buf[65536];
    bool ok = true;
    for (;;) {
        ssize_t r = read(in_fd, buf, sizeof buf);
        if (r == 0) break;
        if (r < 0) { if (errno == EINTR) continue; ok = false; break; }
        size_t off = 0;
        while (off < (size_t)r) {
            ssize_t w = write(out_fd, buf + off, (size_t)r - off);
            if (w > 0) { off += (size_t)w; continue; }
            if (w < 0 && errno == EINTR) continue;
            ok = false;
            break;
        }
        if (!ok) break;
    }
    if (ok && fchmod(out_fd, (mode_t)mode) != 0) ok = false;
    if (ok && fsync(out_fd) != 0 && errno != EINVAL && errno != EROFS) ok = false;
    close(in_fd);
    if (close(out_fd) != 0) ok = false;
    if (ok && rename(tp, dp) != 0) ok = false;
    if (!ok) unlink(tp);
    free(sp); free(dp); free(tp);
    return ok;
}

bool kj_symlink_atomic(const uint8_t *target, size_t tn, const uint8_t *linkpath, size_t ln) {
    char *tg = strndup((const char *)target, tn);
    char *lp = strndup((const char *)linkpath, ln);
    if (!tg || !lp) { free(tg); free(lp); return false; }
    size_t tcap = ln + 64;
    char *tp = malloc(tcap);
    if (!tp) { free(tg); free(lp); return false; }
    static _Atomic uint64_t sym_seq = 0;
    bool made = false;
    for (int attempt = 0; attempt < 32; attempt++) {
        uint64_t seq = atomic_fetch_add(&sym_seq, 1);
        snprintf(tp, tcap, "%s.kaiju-sym.%ld.%llu", lp, (long)getpid(), (unsigned long long)seq);
        if (symlink(tg, tp) == 0) { made = true; break; }
        if (errno != EEXIST) break;
    }
    bool ok = made && rename(tp, lp) == 0;
    if (!ok && made) unlink(tp);
    free(tg); free(lp); free(tp);
    return ok;
}

size_t kj_mkdtemp(const uint8_t *prefix, size_t plen, uint8_t *to, size_t room) {
    char tmpl[256];
    if (plen == 0 || plen + 7 >= sizeof tmpl) return 0;
    memcpy(tmpl, prefix, plen);
    memcpy(tmpl + plen, "XXXXXX", 7);
    char *made = mkdtemp(tmpl);
    if (!made) return 0;
    size_t n = strlen(made);
    if (n > room) { rmdir(made); return 0; }
    memcpy(to, made, n);
    return n;
}

bool kj_read_line_stdin(uint8_t *to, size_t room, size_t *out_len) {
    *out_len = 0;
    size_t n = 0;
    while (n < room) {
        uint8_t ch = 0;
        ssize_t r = read(STDIN_FILENO, &ch, 1);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) { *out_len = n; return n > 0; }
        if (ch == '\n') break;
        if (ch != '\r') to[n++] = ch;
    }
    *out_len = n;
    return true;
}
