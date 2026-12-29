// The Wayland window: the surface with OpenGL, the keyboard, the pointer, the clipboard and the input method.
#include "shim.h"
#include "cursor-shape.h"
#include "fractional-scale.h"
#include "primary-selection.h"
#include "text-input.h"
#include "viewporter.h"
#include "xdg-activation.h"
#include "xdg-decoration.h"
#include "xdg-shell.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/signalfd.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-egl.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon.h>

// These are the names from <linux/input-event-codes.h>. That file also defines EV_KEY, which has a different meaning here.
enum { BTN_EXTRA = 0x114, BTN_LEFT = 0x110, BTN_MIDDLE = 0x112, BTN_RIGHT = 0x111, BTN_SIDE = 0x113 };

// ---- Events ----

typedef struct { KjEvent e; char *text; } Queued;
static Queued *queue;
static size_t queue_len, queue_cap, queue_at;
static char *given;

void kj_push(KjEvent e, const char *text, size_t len) {
    if (queue_len == queue_cap) {
        queue_cap = queue_cap ? queue_cap * 2 : 64;
        queue = realloc(queue, queue_cap * sizeof *queue);
    }
    char *copy = NULL;
    if (len) { copy = malloc(len); memcpy(copy, text, len); }
    e.text_len = len;
    queue[queue_len++] = (Queued){e, copy};
}

// Push an event that takes over the memory of its data.
void kj_push_owned(KjEvent e, char *data) {
    kj_push(e, NULL, 0);
    queue[queue_len - 1].text = data;
}
const void *kj_given(void) { return given; }

bool kj_next(KjEvent *e) {
    free(given);
    given = NULL;
    if (queue_at == queue_len) { queue_at = queue_len = 0; return false; }
    *e = queue[queue_at].e;
    given = queue[queue_at++].text;
    return true;
}

// Copy the text of the event that kj_next gave.
void kj_text(uint8_t *to, size_t room) { if (given) memcpy(to, given, room); }

// ---- Files to wait for ----

typedef struct { int fd; short events; void (*ready)(int fd, void *data); void *data; } Watch;
static Watch watches[64];
static size_t watch_count;

static void watch(int fd, short events, void (*ready)(int, void *), void *data) {
    if (watch_count < 64) watches[watch_count++] = (Watch){fd, events, ready, data};
}
void kj_watch_fd(int fd, void (*ready)(int, void *), void *data) { watch(fd, POLLIN, ready, data); }
void kj_watch_fd_events(int fd, short events, void (*ready)(int, void *), void *data) { watch(fd, events, ready, data); }
static void unwatch(int fd) {
    for (size_t i = 0; i < watch_count; i++) if (watches[i].fd == fd) { watches[i] = watches[--watch_count]; return; }
}
void kj_unwatch_fd(int fd) { unwatch(fd); }

// ---- State ----

static struct wl_display *display;
static struct wl_compositor *compositor;
static struct wl_surface *surface;
static struct xdg_wm_base *wm;
static struct xdg_surface *shell_surface;
static struct xdg_toplevel *toplevel;
static struct zxdg_decoration_manager_v1 *decorations;
static struct wp_viewporter *viewporter;
static struct wp_viewport *viewport;
static struct wp_fractional_scale_manager_v1 *scales;
static struct wl_seat *seat;
static struct wl_keyboard *keyboard;
static struct wl_pointer *pointer;
static struct wp_cursor_shape_manager_v1 *shapes;
static struct wp_cursor_shape_device_v1 *shape_device;
static struct wl_data_device_manager *data_manager;
static struct wl_data_device *data_device;
static struct zwp_primary_selection_device_manager_v1 *primary_manager;
static struct zwp_primary_selection_device_v1 *primary_device;
static struct zwp_text_input_manager_v3 *input_manager;
static struct zwp_text_input_v3 *text_input;
static struct xdg_activation_v1 *activation;
static struct wl_egl_window *egl_window;
static struct wl_callback *frame;

static EGLDisplay egl = EGL_NO_DISPLAY;
static EGLContext context = EGL_NO_CONTEXT;
static EGLSurface egl_surface = EGL_NO_SURFACE;
static EGLConfig egl_config;
static pthread_t egl_thread;
static int egl_done_fd = -1;
static int32_t egl_init_err;
static bool egl_pending;
static _Atomic bool egl_done;
static bool gl_ready;

static int32_t width = 960, height = 600, next_width, next_height;
static uint32_t scale = 120;
static bool configured, fullscreen, next_fullscreen, offscreen, child_ended;
static uint32_t serial, pointer_serial, pointer_shape = 9;
static double pointer_x, pointer_y;

static struct xkb_context *xkb;
static struct xkb_keymap *keymap, *us_keymap;
static struct xkb_state *keys, *us_keys;
static struct xkb_compose_state *compose;
static bool key_extras_ready;
static char *pending_keymap;
static size_t pending_keymap_len;
static bool pending_keymap_dirty;
static uint32_t pending_down, pending_latched, pending_locked, pending_group;
static bool has_pending_mods;
static uint32_t mods;
static int repeat_fd = -1, repeat_rate = 25, repeat_delay = 400;
static uint32_t repeat_key;

static int32_t pixels(int32_t v) { return ((int64_t)v * scale + 60) / 120; }

static void apply_size(void) {
    if (egl_window) wl_egl_window_resize(egl_window, pixels(width), pixels(height), 0, 0);
    if (viewport) wp_viewport_set_destination(viewport, width, height);
    kj_push((KjEvent){.kind = EV_RESIZE, .a = pixels(width), .b = pixels(height), .c = scale, .d = fullscreen}, NULL, 0);
}

// ---- The window ----

static void on_ping(void *d, struct xdg_wm_base *b, uint32_t s) { xdg_wm_base_pong(b, s); }
static const struct xdg_wm_base_listener wm_listener = {on_ping};

static void on_configure(void *d, struct xdg_surface *s, uint32_t id) {
    xdg_surface_ack_configure(s, id);
    int32_t w = next_width > 0 ? next_width : width, h = next_height > 0 ? next_height : height;
    bool changed = !configured || w != width || h != height || fullscreen != next_fullscreen;
    width = w; height = h; fullscreen = next_fullscreen;
    configured = true;
    if (changed) apply_size();
}
static const struct xdg_surface_listener surface_listener = {on_configure};

static void on_toplevel(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *states) {
    next_width = w; next_height = h; next_fullscreen = false;
    uint32_t *s;
    wl_array_for_each(s, states) if (*s == XDG_TOPLEVEL_STATE_FULLSCREEN) next_fullscreen = true;
}
static void on_close(void *d, struct xdg_toplevel *t) { kj_push((KjEvent){.kind = EV_CLOSE}, NULL, 0); }
static void on_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) {}
static void on_wm_caps(void *d, struct xdg_toplevel *t, struct wl_array *c) {}
static const struct xdg_toplevel_listener toplevel_listener = {on_toplevel, on_close, on_bounds, on_wm_caps};

static void on_scale(void *d, struct wp_fractional_scale_v1 *f, uint32_t s) {
    if (s == scale || s == 0) return;
    scale = s;
    if (configured) apply_size();
}
static const struct wp_fractional_scale_v1_listener scale_listener = {on_scale};

static void on_surface_enter(void *d, struct wl_surface *s, struct wl_output *o) {}
static void on_surface_leave(void *d, struct wl_surface *s, struct wl_output *o) {}
static void on_buffer_scale(void *d, struct wl_surface *s, int32_t factor) { if (!scales) on_scale(NULL, NULL, factor * 120); }
static void on_buffer_transform(void *d, struct wl_surface *s, uint32_t t) {}
static const struct wl_surface_listener wl_surface_listener_ = {on_surface_enter, on_surface_leave, on_buffer_scale, on_buffer_transform};

static void on_frame(void *d, struct wl_callback *c, uint32_t t) { wl_callback_destroy(c); frame = NULL; }
static const struct wl_callback_listener frame_listener = {on_frame};

// ---- The keyboard ----

static void read_mods(void) {
    mods = 0;
    const struct { const char *name; uint32_t bit; } names[] = {
        {XKB_MOD_NAME_SHIFT, MOD_SHIFT}, {XKB_MOD_NAME_ALT, MOD_ALT}, {XKB_MOD_NAME_CTRL, MOD_CTRL}, {XKB_MOD_NAME_LOGO, MOD_SUPER},
        {XKB_MOD_NAME_CAPS, MOD_CAPS}, {XKB_MOD_NAME_NUM, MOD_NUM},
    };
    for (size_t i = 0; i < 6; i++) if (xkb_state_mod_name_is_active(keys, names[i].name, XKB_STATE_MODS_EFFECTIVE) > 0) mods |= names[i].bit;
}

static void ensure_keymap(void) {
    if (!pending_keymap_dirty) return;
    pending_keymap_dirty = false;
    if (!pending_keymap) return;
    if (!xkb) xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (xkb) {
        struct xkb_keymap *m = xkb_keymap_new_from_buffer(xkb, pending_keymap, pending_keymap_len, XKB_KEYMAP_FORMAT_TEXT_V1, 0);
        if (m) {
            xkb_keymap_unref(keymap);
            xkb_state_unref(keys);
            keymap = m;
            keys = xkb_state_new(m);
            if (has_pending_mods && keys) {
                xkb_state_update_mask(keys, pending_down, pending_latched, pending_locked, 0, 0, pending_group);
                read_mods();
            }
        }
    }
    free(pending_keymap);
    pending_keymap = NULL;
    pending_keymap_len = 0;
}

static void on_keymap(void *d, struct wl_keyboard *k, uint32_t format, int32_t fd, uint32_t size) {
    char *map = format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 ? mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    if (map != MAP_FAILED) {
        size_t len = strnlen(map, size);
        free(pending_keymap);
        pending_keymap = malloc(len + 1);
        if (pending_keymap) {
            memcpy(pending_keymap, map, len);
            pending_keymap[len] = 0;
            pending_keymap_len = len;
            pending_keymap_dirty = true;
        }
        munmap(map, size);
    }
    close(fd);
}

static void stop_repeat(void) {
    repeat_key = 0;
    timerfd_settime(repeat_fd, 0, &(struct itimerspec){0}, NULL);
}

static void on_key_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *f, struct wl_array *held) {
    serial = s;
    kj_push((KjEvent){.kind = EV_FOCUS, .a = 1}, NULL, 0);
}
static void on_key_leave(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *f) {
    stop_repeat();
    if (compose) xkb_compose_state_reset(compose);
    kj_push((KjEvent){.kind = EV_FOCUS, .a = 0}, NULL, 0);
}

static xkb_keysym_t plain_sym(struct xkb_keymap *map, xkb_keycode_t code, xkb_layout_index_t layout) {
    const xkb_keysym_t *syms;
    return xkb_keymap_key_get_syms_by_level(map, code, layout, 0, &syms) == 1 ? syms[0] : XKB_KEY_NoSymbol;
}

static void ensure_key_extras(void) {
    if (key_extras_ready || !xkb) return;
    key_extras_ready = true;
    const char *locale = getenv("LC_ALL");
    if (!locale || !*locale) locale = getenv("LC_CTYPE");
    if (!locale || !*locale) locale = getenv("LANG");
    struct xkb_compose_table *table = xkb_compose_table_new_from_locale(xkb, locale && *locale ? locale : "C", XKB_COMPOSE_COMPILE_NO_FLAGS);
    if (table) { compose = xkb_compose_state_new(table, XKB_COMPOSE_STATE_NO_FLAGS); xkb_compose_table_unref(table); }
    us_keymap = xkb_keymap_new_from_names(xkb, &(struct xkb_rule_names){.layout = "us"}, XKB_KEYMAP_COMPILE_NO_FLAGS);
}

// `action` is 0 for a release, 1 for a press and 2 for a repeat.
static void send_key(uint32_t key, uint32_t action) {
    ensure_keymap();
    if (!keys) return;
    ensure_key_extras();
    xkb_keycode_t code = key + 8;
    xkb_keysym_t sym = xkb_state_key_get_one_sym(keys, code);
    char text[128];
    int len = 0;
    if (action && compose) {
        if (action == 1) xkb_compose_state_feed(compose, sym);
        switch (action == 1 ? xkb_compose_state_get_status(compose) : XKB_COMPOSE_NOTHING) {
        case XKB_COMPOSE_COMPOSING: return;
        case XKB_COMPOSE_CANCELLED: xkb_compose_state_reset(compose); return;
        case XKB_COMPOSE_COMPOSED:
            len = xkb_compose_state_get_utf8(compose, text, sizeof text);
            sym = xkb_compose_state_get_one_sym(compose);
            xkb_compose_state_reset(compose);
            break;
        default: break;
        }
    }
    if (!len) {
        len = xkb_keysym_to_utf8(sym, text, sizeof text);
        if (len > 0) len--;
    }
    kj_push((KjEvent){.kind = EV_KEY, .a = action, .b = sym, .c = plain_sym(keymap, code, xkb_state_key_get_layout(keys, code)),
                      .d = us_keymap ? plain_sym(us_keymap, code, 0) : 0, .mods = mods, .extra = key}, text, len > 0 ? len : 0);
}

static void on_key(void *d, struct wl_keyboard *k, uint32_t s, uint32_t time, uint32_t key, uint32_t state) {
    serial = s;
    if (state == WL_KEYBOARD_KEY_STATE_RELEASED) {
        if (key == repeat_key) stop_repeat();
        send_key(key, 0);
        return;
    }
    send_key(key, 1);
    if (repeat_rate > 0 && keymap && xkb_keymap_key_repeats(keymap, key + 8)) {
        repeat_key = key;
        long gap = 1000000000L / repeat_rate;
        struct itimerspec t = {.it_value = {repeat_delay / 1000, repeat_delay % 1000 * 1000000L}, .it_interval = {gap / 1000000000L, gap % 1000000000L}};
        if (!t.it_value.tv_sec && !t.it_value.tv_nsec) t.it_value.tv_nsec = 1;
        timerfd_settime(repeat_fd, 0, &t, NULL);
    }
}
static void on_repeat(int fd, void *data) {
    uint64_t n;
    if (read(fd, &n, sizeof n) != sizeof n || !repeat_key) return;
    if (n > 8) n = 8;
    while (n--) send_key(repeat_key, 2);
}

static void on_mods(void *d, struct wl_keyboard *k, uint32_t s, uint32_t down, uint32_t latched, uint32_t locked, uint32_t group) {
    pending_down = down; pending_latched = latched; pending_locked = locked; pending_group = group;
    has_pending_mods = true;
    if (!keys && (down | latched | locked) == 0) { mods = 0; return; }
    ensure_keymap();
    if (!keys) return;
    xkb_state_update_mask(keys, down, latched, locked, 0, 0, group);
    uint32_t before = mods;
    read_mods();
    // The pointer changes over a link when Ctrl goes down.
    if ((before ^ mods) & MOD_CTRL) kj_push((KjEvent){.kind = EV_MOTION, .x = pointer_x * scale / 120, .y = pointer_y * scale / 120, .mods = mods, .a = 1}, NULL, 0);
}
static void on_repeat_info(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay) { repeat_rate = rate; repeat_delay = delay; }
static const struct wl_keyboard_listener keyboard_listener = {on_keymap, on_key_enter, on_key_leave, on_key, on_mods, on_repeat_info};

// ---- The pointer ----

static struct { double x, y; int32_t steps_x, steps_y; bool any; } scroll;

static void set_shape(void) {
    if (!shapes || !pointer || !pointer_serial) return;
    if (!shape_device) shape_device = wp_cursor_shape_manager_v1_get_pointer(shapes, pointer);
    wp_cursor_shape_device_v1_set_shape(shape_device, pointer_serial, pointer_shape);
}
void kj_pointer(uint32_t shape) {
    if (shape == pointer_shape) return;
    pointer_shape = shape;
    if (!egl_pending) set_shape();
}

static void motion(wl_fixed_t x, wl_fixed_t y) {
    pointer_x = wl_fixed_to_double(x); pointer_y = wl_fixed_to_double(y);
    kj_push((KjEvent){.kind = EV_MOTION, .x = pointer_x * scale / 120, .y = pointer_y * scale / 120, .mods = mods}, NULL, 0);
}
static void on_enter(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *f, wl_fixed_t x, wl_fixed_t y) {
    pointer_serial = s;
    set_shape();
    motion(x, y);
}
static void on_leave(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *f) { kj_push((KjEvent){.kind = EV_LEAVE}, NULL, 0); }
static void on_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) { motion(x, y); }
static void on_button(void *d, struct wl_pointer *p, uint32_t s, uint32_t t, uint32_t button, uint32_t state) {
    serial = s;
    uint32_t n = button == BTN_LEFT ? 0 : button == BTN_MIDDLE ? 1 : button == BTN_RIGHT ? 2 : button == BTN_SIDE ? 8 : button == BTN_EXTRA ? 9 : 99;
    if (n == 99) return;
    kj_push((KjEvent){.kind = EV_BUTTON, .a = n, .b = state, .c = t, .x = pointer_x * scale / 120, .y = pointer_y * scale / 120, .mods = mods}, NULL, 0);
}
static void on_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t axis, wl_fixed_t v) {
    if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) scroll.y += wl_fixed_to_double(v); else scroll.x += wl_fixed_to_double(v);
    scroll.any = true;
}
static void on_axis_source(void *d, struct wl_pointer *p, uint32_t s) {}
static void on_axis_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t axis) {}
static void on_axis_step(void *d, struct wl_pointer *p, uint32_t axis, int32_t n) {
    if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) scroll.steps_y += n * 120; else scroll.steps_x += n * 120;
}
static void on_axis_120(void *d, struct wl_pointer *p, uint32_t axis, int32_t n) {
    if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) scroll.steps_y += n; else scroll.steps_x += n;
}
static void on_axis_way(void *d, struct wl_pointer *p, uint32_t axis, uint32_t way) {}
static void on_pointer_frame(void *d, struct wl_pointer *p) {
    if (scroll.any) {
        // A wheel gives steps, and a touchpad gives pixels.
        bool wheel = scroll.steps_x || scroll.steps_y;
        kj_push((KjEvent){.kind = EV_SCROLL, .a = wheel, .mods = mods, .x = wheel ? scroll.steps_x / 120.0 : scroll.x * scale / 120,
                          .y = wheel ? scroll.steps_y / 120.0 : scroll.y * scale / 120}, NULL, 0);
    }
    memset(&scroll, 0, sizeof scroll);
}
static const struct wl_pointer_listener pointer_listener = {
    on_enter, on_leave, on_motion, on_button, on_axis, on_pointer_frame, on_axis_source, on_axis_stop, on_axis_step, on_axis_120, on_axis_way,
};

// ---- The input method ----

static char *preedit, *commit;
static int32_t preedit_at = -1;

static void on_input_enter(void *d, struct zwp_text_input_v3 *t, struct wl_surface *s) {
    zwp_text_input_v3_enable(t);
    zwp_text_input_v3_set_content_type(t, ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE, ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_TERMINAL);
    zwp_text_input_v3_commit(t);
}
static void on_input_leave(void *d, struct zwp_text_input_v3 *t, struct wl_surface *s) {
    zwp_text_input_v3_disable(t);
    zwp_text_input_v3_commit(t);
    kj_push((KjEvent){.kind = EV_PREEDIT}, NULL, 0);
}
static void on_preedit(void *d, struct zwp_text_input_v3 *t, const char *text, int32_t from, int32_t to) {
    free(preedit);
    preedit = text ? strdup(text) : NULL;
    preedit_at = from;
}
static void on_commit(void *d, struct zwp_text_input_v3 *t, const char *text) { free(commit); commit = text ? strdup(text) : NULL; }
static void on_delete(void *d, struct zwp_text_input_v3 *t, uint32_t before, uint32_t after) {}
static void on_input_done(void *d, struct zwp_text_input_v3 *t, uint32_t s) {
    if (commit) kj_push((KjEvent){.kind = EV_COMMIT}, commit, strlen(commit));
    kj_push((KjEvent){.kind = EV_PREEDIT, .a = preedit_at < 0 ? 0 : preedit_at}, preedit, preedit ? strlen(preedit) : 0);
    free(commit); free(preedit);
    commit = preedit = NULL;
}
static const struct zwp_text_input_v3_listener input_listener = {on_input_enter, on_input_leave, on_preedit, on_commit, on_delete, on_input_done};

// Tell the input method where the cursor is, in pixels.
void kj_input_at(int32_t x, int32_t y, int32_t w, int32_t h) {
    if (egl_pending) return;
    static int32_t old[4];
    int32_t now[4] = {x, y, w, h};
    if (!text_input || !memcmp(old, now, sizeof old)) return;
    memcpy(old, now, sizeof old);
    zwp_text_input_v3_set_cursor_rectangle(text_input, x * 120 / (int32_t)scale, y * 120 / (int32_t)scale, w * 120 / (int32_t)scale, h * 120 / (int32_t)scale);
    zwp_text_input_v3_commit(text_input);
}

// ---- The clipboard ----

typedef struct { bool text, utf8, files; } Offer;
typedef struct { char *text; size_t len; } Source;
typedef struct { char *text; size_t len, at; } Sending;
typedef struct { char *text; size_t len, cap; uint32_t kind, primary; } Receiving;

static struct wl_data_offer *selection, *drag;
static struct zwp_primary_selection_offer_v1 *primary;

static void note_mime(Offer *o, const char *mime) {
    if (!strcmp(mime, "text/plain;charset=utf-8")) o->utf8 = true;
    if (!strcmp(mime, "text/plain") || !strcmp(mime, "UTF8_STRING")) o->text = true;
    if (!strcmp(mime, "text/uri-list")) o->files = true;
}
static void on_offer_mime(void *d, struct wl_data_offer *o, const char *mime) { note_mime(d, mime); }
static void on_offer_actions(void *d, struct wl_data_offer *o, uint32_t a) {}
static void on_offer_action(void *d, struct wl_data_offer *o, uint32_t a) {}
static const struct wl_data_offer_listener offer_listener = {on_offer_mime, on_offer_actions, on_offer_action};
static void on_primary_mime(void *d, struct zwp_primary_selection_offer_v1 *o, const char *mime) { note_mime(d, mime); }
static const struct zwp_primary_selection_offer_v1_listener primary_offer_listener = {on_primary_mime};

static void receive_more(int fd, void *data) {
    Receiving *r = data;
    while (true) {
        if (r->cap - r->len < 65536) { r->cap = r->cap ? r->cap * 2 : 131072; r->text = realloc(r->text, r->cap); }
        ssize_t n = read(fd, r->text + r->len, r->cap - r->len);
        if (n > 0 && r->len < 256u << 20) { r->len += n; continue; }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        break;
    }
    kj_push((KjEvent){.kind = r->kind, .a = r->primary}, r->text, r->len);
    unwatch(fd);
    close(fd);
    free(r->text);
    free(r);
}
static int receive(uint32_t kind, uint32_t is_primary, int *write_end) {
    int p[2];
    if (pipe2(p, O_CLOEXEC)) return -1;
    fcntl(p[0], F_SETFL, O_NONBLOCK);
    Receiving *r = calloc(1, sizeof *r);
    r->kind = kind; r->primary = is_primary;
    kj_watch_fd(p[0], receive_more, r);
    *write_end = p[1];
    return p[0];
}

static void drop_offer(struct wl_data_offer *o) {
    if (!o) return;
    free(wl_data_offer_get_user_data(o));
    wl_data_offer_destroy(o);
}
static void on_data_offer(void *d, struct wl_data_device *v, struct wl_data_offer *o) { wl_data_offer_add_listener(o, &offer_listener, calloc(1, sizeof(Offer))); }
static void on_selection(void *d, struct wl_data_device *v, struct wl_data_offer *o) { drop_offer(selection); selection = o; }
static void on_drag_enter(void *d, struct wl_data_device *v, uint32_t s, struct wl_surface *f, wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *o) {
    drag = o;
    if (!o) return;
    Offer *mimes = wl_data_offer_get_user_data(o);
    wl_data_offer_accept(o, s, mimes->files ? "text/uri-list" : mimes->utf8 ? "text/plain;charset=utf-8" : mimes->text ? "text/plain" : NULL);
    wl_data_offer_set_actions(o, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
}
static void on_drag_leave(void *d, struct wl_data_device *v) { if (drag != selection) drop_offer(drag); drag = NULL; }
static void on_drag_motion(void *d, struct wl_data_device *v, uint32_t t, wl_fixed_t x, wl_fixed_t y) {}
static void on_drop(void *d, struct wl_data_device *v) {
    if (!drag) return;
    Offer *mimes = wl_data_offer_get_user_data(drag);
    int to;
    if ((mimes->files || mimes->utf8 || mimes->text) && receive(mimes->files ? EV_DROP : EV_PASTE, 0, &to) >= 0) {
        wl_data_offer_receive(drag, mimes->files ? "text/uri-list" : mimes->utf8 ? "text/plain;charset=utf-8" : "text/plain", to);
        close(to);
        wl_data_offer_finish(drag);
    }
}
static const struct wl_data_device_listener data_listener = {on_data_offer, on_drag_enter, on_drag_leave, on_drag_motion, on_drop, on_selection};

static void on_primary_offer(void *d, struct zwp_primary_selection_device_v1 *v, struct zwp_primary_selection_offer_v1 *o) {
    zwp_primary_selection_offer_v1_add_listener(o, &primary_offer_listener, calloc(1, sizeof(Offer)));
}
static void on_primary(void *d, struct zwp_primary_selection_device_v1 *v, struct zwp_primary_selection_offer_v1 *o) {
    if (primary) { free(zwp_primary_selection_offer_v1_get_user_data(primary)); zwp_primary_selection_offer_v1_destroy(primary); }
    primary = o;
}
static const struct zwp_primary_selection_device_v1_listener primary_listener = {on_primary_offer, on_primary};

// Ask for the clipboard. The text comes later as EV_PASTE.
bool kj_paste(bool from_primary) {
    if (egl_pending) return false;
    Offer *mimes = from_primary ? (primary ? zwp_primary_selection_offer_v1_get_user_data(primary) : NULL) : (selection ? wl_data_offer_get_user_data(selection) : NULL);
    if (!mimes || !(mimes->utf8 || mimes->text)) return false;
    const char *mime = mimes->utf8 ? "text/plain;charset=utf-8" : "text/plain";
    int to;
    if (receive(EV_PASTE, from_primary, &to) < 0) return false;
    if (from_primary) zwp_primary_selection_offer_v1_receive(primary, mime, to); else wl_data_offer_receive(selection, mime, to);
    close(to);
    return true;
}

static void send_more(int fd, void *data) {
    Sending *s = data;
    while (s->at < s->len) {
        ssize_t n = write(fd, s->text + s->at, s->len - s->at);
        if (n > 0) { s->at += n; continue; }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        break;
    }
    unwatch(fd);
    close(fd);
    free(s->text);
    free(s);
}
static void send_text(Source *from, int fd) {
    fcntl(fd, F_SETFL, O_NONBLOCK);
    Sending *s = calloc(1, sizeof *s);
    s->text = malloc(from->len + 1);
    memcpy(s->text, from->text, from->len);
    s->len = from->len;
    watch(fd, POLLOUT, send_more, s);
}
static void free_source(Source *s) { free(s->text); free(s); }
static void on_target(void *d, struct wl_data_source *s, const char *mime) {}
static void on_send(void *d, struct wl_data_source *s, const char *mime, int32_t fd) { send_text(d, fd); }
static void on_cancelled(void *d, struct wl_data_source *s) { wl_data_source_destroy(s); free_source(d); }
static void on_dnd_drop(void *d, struct wl_data_source *s) {}
static void on_dnd_finished(void *d, struct wl_data_source *s) {}
static void on_dnd_action(void *d, struct wl_data_source *s, uint32_t a) {}
static const struct wl_data_source_listener source_listener = {on_target, on_send, on_cancelled, on_dnd_drop, on_dnd_finished, on_dnd_action};
static void on_primary_send(void *d, struct zwp_primary_selection_source_v1 *s, const char *mime, int32_t fd) { send_text(d, fd); }
static void on_primary_cancelled(void *d, struct zwp_primary_selection_source_v1 *s) { zwp_primary_selection_source_v1_destroy(s); free_source(d); }
static const struct zwp_primary_selection_source_v1_listener primary_source_listener = {on_primary_send, on_primary_cancelled};

void kj_copy(const uint8_t *text, size_t len, bool to_primary) {
    if (egl_pending) return;
    static const char *mimes[] = {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING", "STRING", "TEXT"};
    if (to_primary ? !primary_device : !data_device) return;
    Source *s = calloc(1, sizeof *s);
    s->text = malloc(len + 1);
    memcpy(s->text, text, len);
    s->len = len;
    if (to_primary) {
        struct zwp_primary_selection_source_v1 *source = zwp_primary_selection_device_manager_v1_create_source(primary_manager);
        for (int i = 0; i < 5; i++) zwp_primary_selection_source_v1_offer(source, mimes[i]);
        zwp_primary_selection_source_v1_add_listener(source, &primary_source_listener, s);
        zwp_primary_selection_device_v1_set_selection(primary_device, source, serial);
    } else {
        struct wl_data_source *source = wl_data_device_manager_create_data_source(data_manager);
        for (int i = 0; i < 5; i++) wl_data_source_offer(source, mimes[i]);
        wl_data_source_add_listener(source, &source_listener, s);
        wl_data_device_set_selection(data_device, source, serial);
    }
}

// ---- Start ----

static void on_seat_caps(void *d, struct wl_seat *s, uint32_t caps) {
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !keyboard) { keyboard = wl_seat_get_keyboard(s); wl_keyboard_add_listener(keyboard, &keyboard_listener, NULL); }
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !pointer) { pointer = wl_seat_get_pointer(s); wl_pointer_add_listener(pointer, &pointer_listener, NULL); }
}
static void on_seat_name(void *d, struct wl_seat *s, const char *n) {}
static const struct wl_seat_listener seat_listener = {on_seat_caps, on_seat_name};

static uint32_t least(uint32_t a, uint32_t b) { return a < b ? a : b; }

static void on_global(void *d, struct wl_registry *r, uint32_t name, const char *kind, uint32_t v) {
#define BIND(to, type, most) if (!to && !strcmp(kind, type##_interface.name)) { to = wl_registry_bind(r, name, &type##_interface, least(v, most)); return; }
    BIND(compositor, wl_compositor, 6)
    BIND(wm, xdg_wm_base, 6)
    BIND(seat, wl_seat, 9)
    BIND(decorations, zxdg_decoration_manager_v1, 1)
    BIND(viewporter, wp_viewporter, 1)
    BIND(scales, wp_fractional_scale_manager_v1, 1)
    BIND(shapes, wp_cursor_shape_manager_v1, 1)
    BIND(data_manager, wl_data_device_manager, 3)
    BIND(primary_manager, zwp_primary_selection_device_manager_v1, 1)
    BIND(input_manager, zwp_text_input_manager_v3, 1)
    BIND(activation, xdg_activation_v1, 1)
}
static void on_global_gone(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener registry_listener = {on_global, on_global_gone};

static void on_signal(int fd, void *data) {
    struct signalfd_siginfo s;
    while (read(fd, &s, sizeof s) == sizeof s) {
        if (s.ssi_signo == SIGCHLD) child_ended = true; else kj_push((KjEvent){.kind = EV_RELOAD}, NULL, 0);
    }
}

// Call this before the first thread and before kj_spawn.
void kj_start(void) {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGCHLD); sigaddset(&set, SIGUSR1); sigaddset(&set, SIGUSR2);
    sigprocmask(SIG_BLOCK, &set, NULL);
    signal(SIGPIPE, SIG_IGN);
    kj_watch_fd(signalfd(-1, &set, SFD_NONBLOCK | SFD_CLOEXEC), on_signal, NULL);
    kj_picture_start();
}

// Connect to the compositor. The program can start its other work while the answers come.
bool kj_connect(void) {
    display = wl_display_connect(NULL);
    if (!display) return false;
    repeat_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    kj_watch_fd(repeat_fd, on_repeat, NULL);
    wl_registry_add_listener(wl_display_get_registry(display), &registry_listener, NULL);
    wl_display_roundtrip(display);
    return compositor && wm && seat;
}

static bool make_context(EGLConfig config) {
    const int versions[][2] = {{4, 3}, {3, 3}};
    for (int i = 0; i < 2 && context == EGL_NO_CONTEXT; i++) {
        EGLint want[] = {EGL_CONTEXT_MAJOR_VERSION, versions[i][0], EGL_CONTEXT_MINOR_VERSION, versions[i][1], EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
        context = eglCreateContext(egl, config, EGL_NO_CONTEXT, want);
    }
    return context != EGL_NO_CONTEXT;
}

static bool choose(EGLConfig *config, EGLint kind) {
    EGLint want[] = {EGL_SURFACE_TYPE, kind, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLConfig all[128];
    EGLint n = 0;
    if (!eglInitialize(egl, NULL, NULL) || !eglBindAPI(EGL_OPENGL_API) || !eglChooseConfig(egl, want, all, 128, &n) || n < 1) return false;
    *config = all[0];
    for (EGLint i = 0; i < n; i++) {
        EGLint r;
        eglGetConfigAttrib(egl, all[i], EGL_RED_SIZE, &r);
        if (r == 8) { *config = all[i]; break; }
    }
    return true;
}

static void *egl_init_worker(void *arg) {
    (void)arg;
    egl = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, display, NULL);
    if (egl == EGL_NO_DISPLAY || !choose(&egl_config, EGL_WINDOW_BIT)) {
        egl_init_err = 1;
    } else if (!make_context(egl_config)) {
        egl_init_err = 2;
    } else {
        egl_init_err = 0;
    }
    atomic_store_explicit(&egl_done, true, memory_order_release);
    if (egl_done_fd >= 0) {
        uint64_t one = 1;
        if (write(egl_done_fd, &one, sizeof one) < 0) {}
    }
    return NULL;
}

int32_t kj_finish_gl(void);

// Create the Wayland surface, wait for initial configure, and kick off EGL init on a background thread.
int32_t kj_open_surface(const uint8_t *title, size_t title_len, const uint8_t *app_id, size_t app_len, int32_t w, int32_t h) {
    if (w > 0) width = w;
    if (h > 0) height = h;
    char *name = strndup((const char *)title, title_len), *id = strndup((const char *)app_id, app_len);
    surface = wl_compositor_create_surface(compositor);
    wl_surface_add_listener(surface, &wl_surface_listener_, NULL);
    if (viewporter) viewport = wp_viewporter_get_viewport(viewporter, surface);
    if (scales && viewport) wp_fractional_scale_v1_add_listener(wp_fractional_scale_manager_v1_get_fractional_scale(scales, surface), &scale_listener, NULL);
    xdg_wm_base_add_listener(wm, &wm_listener, NULL);
    shell_surface = xdg_wm_base_get_xdg_surface(wm, surface);
    xdg_surface_add_listener(shell_surface, &surface_listener, NULL);
    toplevel = xdg_surface_get_toplevel(shell_surface);
    xdg_toplevel_add_listener(toplevel, &toplevel_listener, NULL);
    xdg_toplevel_set_title(toplevel, name);
    xdg_toplevel_set_app_id(toplevel, id);
    if (decorations) zxdg_toplevel_decoration_v1_set_mode(zxdg_decoration_manager_v1_get_toplevel_decoration(decorations, toplevel), ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    wl_seat_add_listener(seat, &seat_listener, NULL);
    if (data_manager) { data_device = wl_data_device_manager_get_data_device(data_manager, seat); wl_data_device_add_listener(data_device, &data_listener, NULL); }
    if (primary_manager) { primary_device = zwp_primary_selection_device_manager_v1_get_device(primary_manager, seat); zwp_primary_selection_device_v1_add_listener(primary_device, &primary_listener, NULL); }
    if (input_manager) { text_input = zwp_text_input_manager_v3_get_text_input(input_manager, seat); zwp_text_input_v3_add_listener(text_input, &input_listener, NULL); }
    const char *token = getenv("XDG_ACTIVATION_TOKEN");
    if (activation && token) xdg_activation_v1_activate(activation, token, surface);
    wl_surface_commit(surface);
    wl_display_flush(display);
    free(name); free(id);
    while (!configured) if (wl_display_dispatch(display) < 0) return 3;
    wl_display_flush(display);

    egl_done_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    atomic_store_explicit(&egl_done, false, memory_order_relaxed);
    egl_init_err = 0;
    gl_ready = false;
    if (egl_done_fd >= 0 && pthread_create(&egl_thread, NULL, egl_init_worker, NULL) == 0) {
        egl_pending = true;
        return 0;
    }
    if (egl_done_fd >= 0) { close(egl_done_fd); egl_done_fd = -1; }
    // Fallback to synchronous init if thread creation failed.
    egl_init_worker(NULL);
    return kj_finish_gl();
}

// Complete EGL window surface binding on the main thread after background EGL initialization finishes.
int32_t kj_finish_gl(void) {
    if (gl_ready) return 0;
    if (egl_pending) {
        pthread_join(egl_thread, NULL);
        egl_pending = false;
    }
    if (egl_done_fd >= 0) { close(egl_done_fd); egl_done_fd = -1; }
    if (egl_init_err != 0) return egl_init_err;
    egl_window = wl_egl_window_create(surface, pixels(width), pixels(height));
    egl_surface = eglCreatePlatformWindowSurface(egl, egl_config, egl_window, NULL);
    if (egl_surface == EGL_NO_SURFACE || !eglMakeCurrent(egl, egl_surface, egl_surface, context)) return 4;
    eglSwapInterval(egl, 0);
    gl_ready = true;
    return 0;
}

// Open the window synchronously. Return 0, or the step that failed.
int32_t kj_open(const uint8_t *title, size_t title_len, const uint8_t *app_id, size_t app_len, int32_t w, int32_t h) {
    int32_t r = kj_open_surface(title, title_len, app_id, app_len, w, h);
    if (r != 0) return r;
    return kj_finish_gl();
}

// Make an OpenGL context without a window, for the tests and for pictures.
int32_t kj_open_offscreen(int32_t w, int32_t h, uint32_t s) {
    offscreen = true;
    gl_ready = true;
    width = w; height = h; scale = s;
    egl = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    EGLConfig config;
    if (egl == EGL_NO_DISPLAY || !choose(&config, EGL_PBUFFER_BIT)) return 1;
    if (!make_context(config)) return 2;
    return eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, context) ? 0 : 4;
}

void kj_size(int32_t *w, int32_t *h, uint32_t *s) { *w = pixels(width); *h = pixels(height); *s = scale; }

// ---- The loop ----

typedef struct { int32_t fd; uint32_t want_write, ready; } KjPty;

// Wait for something to happen, and set `ready` of each PTY: 1 it has output, 2 it takes input, 4 it closed.
// Return bits: 1 a program ended, 2 the window is gone, 4 background EGL init finished.
uint32_t kj_wait(KjPty *ptys, size_t pty_count, int32_t timeout) {
    static struct pollfd *fds;
    static size_t room;
    size_t n = watch_count, first = 1 + pty_count * 2;
    if (room < first + n) { room = first + n + 16; fds = realloc(fds, room * sizeof *fds); }
    if (queue_at < queue_len) timeout = 0;
    for (size_t i = 0; i < pty_count; i++) if (kj_pty_has_data(ptys[i].fd)) timeout = 0;
    bool use_wl = display && !egl_pending;
    if (egl_pending && atomic_load_explicit(&egl_done, memory_order_acquire)) timeout = 0;
    if (use_wl) {
        while (wl_display_prepare_read(display) != 0) if (wl_display_dispatch_pending(display) < 0) return 2;
        if (queue_at < queue_len) timeout = 0;
        wl_display_flush(display);
    }
    fds[0] = (struct pollfd){use_wl ? wl_display_get_fd(display) : (egl_pending ? egl_done_fd : -1), POLLIN, 0};
    for (size_t i = 0; i < pty_count; i++) {
        int rfd = ptys[i].fd >= 0 ? kj_pty_read_fd(ptys[i].fd) : -1;
        fds[1 + i * 2] = (struct pollfd){rfd, POLLIN, 0};
        fds[1 + i * 2 + 1] = (struct pollfd){ptys[i].want_write ? ptys[i].fd : -1, POLLOUT, 0};
    }
    Watch now[64];
    memcpy(now, watches, n * sizeof *now);
    for (size_t i = 0; i < n; i++) fds[first + i] = (struct pollfd){now[i].fd, now[i].events, 0};
    int got = poll(fds, first + n, timeout);
    if (use_wl) {
        if (got > 0 && fds[0].revents & POLLIN) { if (wl_display_read_events(display) < 0) return 2; }
        else wl_display_cancel_read(display);
        if (wl_display_dispatch_pending(display) < 0 || (got > 0 && fds[0].revents & (POLLHUP | POLLERR))) return 2;
    }
    for (size_t i = 0; i < pty_count; i++) {
        short rr = got > 0 ? fds[1 + i * 2].revents : 0;
        short rw = got > 0 ? fds[1 + i * 2 + 1].revents : 0;
        bool has = kj_pty_has_data(ptys[i].fd);
        ptys[i].ready = ((rr & POLLIN) || has ? 1 : 0) | (rw & POLLOUT ? 2 : 0) | ((rr | rw) & (POLLHUP | POLLERR | POLLNVAL) ? 4 : 0);
    }
    if (got > 0) for (size_t i = 0; i < n; i++) if (fds[first + i].revents) now[i].ready(now[i].fd, now[i].data);
    uint32_t out = child_ended ? 1 : 0;
    if (egl_pending && ((got > 0 && (fds[0].revents & POLLIN)) || atomic_load_explicit(&egl_done, memory_order_acquire))) out |= 4;
    child_ended = false;
    return out;
}

double kj_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

bool kj_frame_ready(void) { return offscreen || (gl_ready && configured && !frame); }

void kj_swap(void) {
    if (offscreen) return;
    frame = wl_surface_frame(surface);
    wl_callback_add_listener(frame, &frame_listener, NULL);
    eglSwapBuffers(egl, egl_surface);
}

void *kj_gl(const char *name) { return eglGetProcAddress(name); }

// ---- Requests to the compositor ----

void kj_title(const uint8_t *title, size_t len) {
    if (!toplevel || egl_pending) return;
    char *t = strndup((const char *)title, len > 1024 ? 1024 : len);
    xdg_toplevel_set_title(toplevel, t);
    free(t);
}
void kj_fullscreen(bool on) { if (toplevel && !egl_pending) { if (on) xdg_toplevel_set_fullscreen(toplevel, NULL); else xdg_toplevel_unset_fullscreen(toplevel); } }

// An opaque window costs the compositor less.
void kj_opaque(bool on) {
    if (!surface || egl_pending) return;
    if (!on) { wl_surface_set_opaque_region(surface, NULL); return; }
    struct wl_region *all = wl_compositor_create_region(compositor);
    wl_region_add(all, 0, 0, INT32_MAX, INT32_MAX);
    wl_surface_set_opaque_region(surface, all);
    wl_region_destroy(all);
}

static void on_token(void *d, struct xdg_activation_token_v1 *t, const char *token) {
    xdg_activation_v1_activate(activation, token, surface);
    xdg_activation_token_v1_destroy(t);
}
static const struct xdg_activation_token_v1_listener token_listener = {on_token};
// Ask for attention.
void kj_urgent(void) {
    if (!activation || !surface || egl_pending) return;
    struct xdg_activation_token_v1 *t = xdg_activation_v1_get_activation_token(activation);
    xdg_activation_token_v1_add_listener(t, &token_listener, NULL);
    xdg_activation_token_v1_set_surface(t, surface);
    xdg_activation_token_v1_commit(t);
}

void kj_close(void) {
    kj_ctl_stop();
    if (egl_pending) { pthread_join(egl_thread, NULL); egl_pending = false; }
    if (egl_done_fd >= 0) { close(egl_done_fd); egl_done_fd = -1; }
    free(pending_keymap); pending_keymap = NULL; pending_keymap_len = 0; pending_keymap_dirty = false;
    if (egl != EGL_NO_DISPLAY) { eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); if (egl_surface != EGL_NO_SURFACE) eglDestroySurface(egl, egl_surface); eglTerminate(egl); }
    if (toplevel) xdg_toplevel_destroy(toplevel);
    if (shell_surface) xdg_surface_destroy(shell_surface);
    if (surface) wl_surface_destroy(surface);
    if (display) { wl_display_flush(display); wl_display_disconnect(display); }
}
