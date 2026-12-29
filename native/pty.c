// The program that runs in the terminal, and the files that the terminal watches.
#include "shim.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <pwd.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

// ---- Dedicated PTY reader thread + 4 MiB SPSC ring buffer ----
// Draining the kernel PTY buffer concurrently on a dedicated thread lets the child
// write continuously while the main thread parses escape sequences and renders OpenGL.

#define RING_CAP (4u << 20)
#define RING_MASK (RING_CAP - 1)
#define MAX_STREAMS 64

typedef struct {
    int pty_fd;
    int ev_fd;
    int wake_fd;
    uint8_t *buf;
    pthread_t thread;
    // Separate cache lines prevent false sharing between reader thread and main thread.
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
        // Drain everything currently ready in the kernel PTY buffer without bouncing through poll().
        bool got_any = false;
        bool closed = false;
        while (free_space > 0) {
            size_t pos = head & RING_MASK;
            size_t chunk = RING_CAP - pos;
            if (chunk > free_space) chunk = free_space;
            ssize_t n = read(s->pty_fd, s->buf + pos, chunk);
            if (n > 0) {
                head += (size_t)n;
                free_space -= (size_t)n;
                got_any = true;
                atomic_store_explicit(&s->head, head, memory_order_seq_cst);
                if (!atomic_load_explicit(&s->ev_armed, memory_order_seq_cst)) {
                    if (!atomic_exchange_explicit(&s->ev_armed, true, memory_order_seq_cst)) {
                        uint64_t one = 1;
                        if (write(s->ev_fd, &one, sizeof one) < 0) {}
                    }
                }
                continue;
            }
            if (n < 0 && errno == EINTR) continue;
            if (n < 0 && errno == EAGAIN) break;
            closed = true;
            break;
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

static void start_stream(int master) {
    int slot = -1;
    for (int i = 0; i < MAX_STREAMS; i++) if (!streams[i]) { slot = i; break; }
    if (slot < 0) return;

    int ev_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    int wake_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    uint8_t *buf = mmap(NULL, RING_CAP, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (ev_fd < 0 || wake_fd < 0 || buf == MAP_FAILED) {
        if (ev_fd >= 0) close(ev_fd);
        if (wake_fd >= 0) close(wake_fd);
        if (buf != MAP_FAILED) munmap(buf, RING_CAP);
        return;
    }
    PtyStream *s = calloc(1, sizeof *s);
    s->pty_fd = master;
    s->ev_fd = ev_fd;
    s->wake_fd = wake_fd;
    s->buf = buf;
    if (pthread_create(&s->thread, NULL, pty_reader_thread, s) != 0) {
        close(ev_fd); close(wake_fd); munmap(buf, RING_CAP); free(s);
        return;
    }
    streams[slot] = s;
    last_stream = s;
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

// Start a program on a new PTY. `args` holds strings that end with NUL. Without args, the shell of the user starts.
int32_t kj_spawn(const uint8_t *args, size_t args_len, const uint8_t *cwd, size_t cwd_len, const uint8_t *version, size_t version_len,
                 uint32_t cols, uint32_t rows, uint32_t w, uint32_t h, uint64_t pane_id, int32_t *child) {
    int master = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (master < 0 || grantpt(master) || unlockpt(master)) return -1;
    char name[128];
    if (ptsname_r(master, name, sizeof name)) { close(master); return -1; }
    set_size(master, cols, rows, w, h);

    size_t count = 0;
    for (size_t i = 0; i < args_len; i++) count += args[i] == 0;
    char **argv = calloc(count + 2, sizeof *argv);
    char *copy = malloc(args_len + 1), *dir = strndup((const char *)cwd, cwd_len), *ver = strndup((const char *)version, version_len);
    memcpy(copy, args, args_len);
    char *at = copy;
    for (size_t i = 0; i < count; i++) { argv[i] = at; at += strlen(at) + 1; }
    if (count == 0) {
        const char *shell = getenv("SHELL");
        struct passwd *pw = getpwuid(getuid());
        if (!shell || !*shell) shell = pw && pw->pw_shell && *pw->pw_shell ? pw->pw_shell : "/bin/sh";
        argv[0] = strdup(shell);
    }

    pid_t pid = fork();
    if (pid < 0) { close(master); return -1; }
    if (pid == 0) {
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
        if (dir[0] && !chdir(dir)) setenv("PWD", dir, 1);
        setenv("TERM", "xterm-256color", 1);
        setenv("COLORTERM", "truecolor", 1);
        setenv("TERM_PROGRAM", "kaiju", 1);
        setenv("TERM_PROGRAM_VERSION", ver, 1);
        const char *sock = kj_ctl_path();
        if (sock && *sock) setenv("KAIJU_SOCKET", sock, 1); else unsetenv("KAIJU_SOCKET");
        if (pane_id > 0) {
            char pbuf[32];
            snprintf(pbuf, sizeof pbuf, "%llu", (unsigned long long)pane_id);
            setenv("KAIJU_PANE", pbuf, 1);
        } else unsetenv("KAIJU_PANE");
        // These names tell a program that it runs in a different terminal.
        const char *drop[] = {"VTE_VERSION", "WT_SESSION", "WINDOWID", "KITTY_WINDOW_ID", "KITTY_PID", "KITTY_LISTEN_ON", "KITTY_INSTALLATION_DIR",
                              "KITTY_PUBLIC_KEY", "GHOSTTY_RESOURCES_DIR", "GHOSTTY_BIN_DIR", "GHOSTTY_SHELL_FEATURES", "GHOSTTY_SURFACE_ID", "ALACRITTY_LOG",
                              "ALACRITTY_SOCKET", "ALACRITTY_WINDOW_ID", "WEZTERM_PANE", "WEZTERM_EXECUTABLE", "KONSOLE_VERSION", "TERMINFO",
                              "XDG_ACTIVATION_TOKEN", "DESKTOP_STARTUP_ID", "COLUMNS", "LINES"};
        for (size_t i = 0; i < sizeof drop / sizeof *drop; i++) unsetenv(drop[i]);
        execvp(argv[0], argv);
        fprintf(stderr, "kaiju: cannot start %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    *child = pid;
    fcntl(master, F_SETFL, fcntl(master, F_GETFL) | O_NONBLOCK);
    start_stream(master);
    if (count == 0) free(argv[0]);
    free(argv); free(copy); free(dir); free(ver);
    return master;
}

void kj_pty_size(int32_t fd, uint32_t cols, uint32_t rows, uint32_t w, uint32_t h) { set_size(fd, cols, rows, w, h); }

// Read what is there from the stream ring buffer (or directly if not streamed). Return 0 when empty, -1 at EOF.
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

// The exit status of a program: -1 while it runs, and 128 + the signal after a signal.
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
        close(s->ev_fd);
        close(s->wake_fd);
        munmap(s->buf, RING_CAP);
        free(s);
    }
}

// Stop the reader thread once the child exits, leaving any unread ring bytes drained first.
void kj_pty_finish(int32_t fd) {
    PtyStream *s = find_stream(fd);
    if (!s || s->joined) return;
    atomic_store_explicit(&s->stop, true, memory_order_seq_cst);
    uint64_t one = 1;
    if (write(s->wake_fd, &one, sizeof one) < 0) {}
    pthread_join(s->thread, NULL);
    s->joined = true;
    // Reader thread is stopped: synchronously drain any final kernel bytes into the ring before main reads it.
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

// The name of the program in the foreground, for a check before the window closes.
size_t kj_foreground(int32_t fd, int32_t child, uint8_t *to, size_t room) {
    pid_t group = tcgetpgrp(fd);
    if (group <= 0 || group == child) return 0;
    char path[64];
    snprintf(path, sizeof path, "/proc/%d/comm", group);
    int f = open(path, O_RDONLY | O_CLOEXEC);
    if (f < 0) return 0;
    ssize_t n = read(f, to, room);
    close(f);
    return n > 0 ? n - 1 : 0;
}

// The folder of the program in the terminal.
size_t kj_folder(int32_t fd, int32_t child, uint8_t *to, size_t room) {
    pid_t group = tcgetpgrp(fd);
    char path[64];
    snprintf(path, sizeof path, "/proc/%d/cwd", group > 0 ? group : child);
    ssize_t n = readlink(path, (char *)to, room);
    if (n < 0) { snprintf(path, sizeof path, "/proc/%d/cwd", child); n = readlink(path, (char *)to, room); }
    return n > 0 ? n : 0;
}

// Start a program that does not belong to this terminal, such as a browser or a new window.
bool kj_launch(const uint8_t *args, size_t len, const uint8_t *cwd, size_t cwd_len) {
    char *copy = malloc(len + 1), *dir = strndup((const char *)cwd, cwd_len);
    memcpy(copy, args, len);
    copy[len] = 0;
    char *argv[64] = {0};
    size_t n = 0;
    for (char *at = copy; at < copy + len && n < 63; at += strlen(at) + 1) argv[n++] = at;
    pid_t pid = n ? fork() : -1;
    if (pid == 0) {
        setsid();
        if (fork()) _exit(0);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        signal(SIGPIPE, SIG_DFL);
        int null = open("/dev/null", O_RDWR);
        dup2(null, 0); dup2(null, 1); dup2(null, 2);
        if (dir[0] && chdir(dir)) {}
        execvp(argv[0], argv);
        _exit(127);
    }
    if (pid > 0) waitpid(pid, NULL, 0);
    free(copy); free(dir);
    return pid > 0;
}

// ---- Watched folders ----

static int notify = -1;

static void changed(int fd, void *data) {
    char buf[4096] __attribute__((aligned(8)));
    bool any = false;
    while (read(fd, buf, sizeof buf) > 0) any = true;
    if (any) kj_push((KjEvent){.kind = EV_CHANGED}, NULL, 0);
}

// Send EV_CHANGED when a file in this folder changes.
void kj_watch(const uint8_t *path, size_t len) {
    if (notify < 0) {
        notify = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (notify < 0) return;
        kj_watch_fd(notify, changed, NULL);
    }
    char *p = strndup((const char *)path, len);
    inotify_add_watch(notify, p, IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_DELETE | IN_ONLYDIR);
    free(p);
}
