// The parts of Kaiju that need C: Wayland, EGL, fonts and the PTY call functions back or fork.
// All decisions are in the Blood code. This side only moves data.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    EV_NONE, EV_CLOSE, EV_RESIZE, EV_FOCUS, EV_KEY, EV_MOTION, EV_BUTTON, EV_SCROLL, EV_LEAVE,
    EV_PASTE, EV_PREEDIT, EV_COMMIT, EV_CHANGED, EV_DROP, EV_RELOAD, EV_PICTURE, EV_CTL,
    EV_TOUCH, EV_SIGNAL, EV_NOTIFY_OUT, EV_VISIBILITY, EV_STATE, EV_SERVER_REQ, EV_SERVER_SIG,
};

// Bits of EV_STATE.a
enum {
    WIN_FULLSCREEN = 1,
    WIN_MAXIMIZED  = 2,
    WIN_RESIZING   = 4,
    WIN_TILED      = 8,
    WIN_CSD        = 16,
    WIN_SUSPENDED  = 32,
};

// One event. The text of an event stays valid until the next call of kj_next.
typedef struct {
    uint32_t kind;
    uint32_t win;
    uint32_t a, b, c, d;
    uint32_t mods;
    float x, y;
    uint32_t text_len;
    uint32_t extra;
} KjEvent;

// Bits of KjEvent.mods.
enum { MOD_SHIFT = 1, MOD_ALT = 2, MOD_CTRL = 4, MOD_SUPER = 8, MOD_CAPS = 64, MOD_NUM = 128 };

void kj_push(KjEvent e, const char *text, size_t len);
void kj_watch_fd(int fd, void (*ready)(int fd, void *data), void *data);
void kj_watch_fd_events(int fd, short events, void (*ready)(int fd, void *data), void *data);
void kj_unwatch_fd(int fd);
void kj_push_owned(KjEvent e, char *data);
const void *kj_given(void);
uint32_t kj_current_win_id(void);
void kj_picture_start(void);
int kj_pty_read_fd(int32_t fd);
bool kj_pty_has_data(int32_t fd);
const char *kj_ctl_path(void);
void kj_ctl_stop(void);
int32_t kj_last_session(void);
void kj_server_stop(void);
void kj_gl_clear_cache(void);
void kj_reap_notifies(void);
void kj_log_msg(int level, const char *msg, size_t len);
