// The program that runs in the terminal, and the files that the terminal watches.
#include "shim.h"
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

static void set_size(int fd, uint32_t cols, uint32_t rows, uint32_t w, uint32_t h) {
    struct winsize ws = {.ws_col = cols, .ws_row = rows, .ws_xpixel = w, .ws_ypixel = h};
    ioctl(fd, TIOCSWINSZ, &ws);
}

// Start a program on a new PTY. `args` holds strings that end with NUL. Without args, the shell of the user starts.
int32_t kj_spawn(const uint8_t *args, size_t args_len, const uint8_t *cwd, size_t cwd_len, const uint8_t *version, size_t version_len,
                 uint32_t cols, uint32_t rows, uint32_t w, uint32_t h, int32_t *child) {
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
    if (count == 0) free(argv[0]);
    free(argv); free(copy); free(dir); free(ver);
    return master;
}

void kj_pty_size(int32_t fd, uint32_t cols, uint32_t rows, uint32_t w, uint32_t h) { set_size(fd, cols, rows, w, h); }

// Read what is there. Return 0 when there is nothing now, and -1 at the end.
int64_t kj_read(int32_t fd, uint8_t *to, size_t room) {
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

void kj_close_pty(int32_t fd) { close(fd); }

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
