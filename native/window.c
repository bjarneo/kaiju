// The Wayland windows: multi-window surfaces with shared EGL/OpenGL context,
// keyboard, pointer, touchscreen, clipboard, IME, CSD/SSD decorations, blur, bell,
// toplevel tags, outputs/DPI, and surface bit-depth negotiation.
#include "shim.h"
#include "cursor-shape.h"
#include "ext-background-effect.h"
#include "fractional-scale.h"
#include "primary-selection.h"
#include "text-input.h"
#include "viewporter.h"
#include "xdg-activation.h"
#include "xdg-decoration.h"
#include "xdg-shell.h"
#include "xdg-system-bell.h"
#include "xdg-toplevel-tag.h"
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

enum { BTN_EXTRA = 0x114, BTN_LEFT = 0x110, BTN_MIDDLE = 0x112, BTN_RIGHT = 0x111, BTN_SIDE = 0x113 };

#define MAX_WINDOWS 64
#define MAX_OUTPUTS 16

// ---- Events ----

typedef struct { KjEvent e; char *text; } Queued;
static Queued *queue;
static size_t queue_len, queue_cap, queue_at;
static char *given;
static size_t given_len;

void kj_push(KjEvent e, const char *text, size_t len) {
    if (queue_len == queue_cap) {
        size_t next_cap = queue_cap ? queue_cap * 2 : 64;
        Queued *next = realloc(queue, next_cap * sizeof *queue);
        if (!next) return;
        queue = next;
        queue_cap = next_cap;
    }
    char *copy = NULL;
    if (len) {
        copy = malloc(len);
        if (!copy) return;
        memcpy(copy, text, len);
    }
    e.text_len = (uint32_t)(len > UINT32_MAX ? UINT32_MAX : len);
    queue[queue_len++] = (Queued){e, copy};
}

void kj_push_owned(KjEvent e, char *data) {
    if (queue_len == queue_cap) {
        size_t next_cap = queue_cap ? queue_cap * 2 : 64;
        Queued *next = realloc(queue, next_cap * sizeof *queue);
        if (!next) { free(data); return; }
        queue = next;
        queue_cap = next_cap;
    }
    queue[queue_len++] = (Queued){e, data};
}
const void *kj_given(void) { return given; }

bool kj_next(KjEvent *e) {
    free(given);
    given = NULL;
    given_len = 0;
    if (queue_at == queue_len) { queue_at = queue_len = 0; return false; }
    *e = queue[queue_at].e;
    given = queue[queue_at].text;
    given_len = e->text_len;
    queue_at++;
    return true;
}

void kj_text(uint8_t *to, size_t room) {
    if (given && room > 0) {
        size_t n = room < given_len ? room : given_len;
        memcpy(to, given, n);
    }
}

// ---- Files to wait for ----

#define MAX_WATCHES 256

typedef struct { int fd; short events; void (*ready)(int fd, void *data); void *data; uint64_t gen; } Watch;
static Watch watches[MAX_WATCHES];
static size_t watch_count;
static uint64_t next_watch_gen = 1;

static void watch(int fd, short events, void (*ready)(int, void *), void *data) {
    if (fd < 0) return;
    for (size_t i = 0; i < watch_count; i++) {
        if (watches[i].fd == fd) {
            watches[i] = (Watch){fd, events, ready, data, next_watch_gen++};
            return;
        }
    }
    if (watch_count < MAX_WATCHES) watches[watch_count++] = (Watch){fd, events, ready, data, next_watch_gen++};
}
void kj_watch_fd(int fd, void (*ready)(int, void *), void *data) { watch(fd, POLLIN, ready, data); }
void kj_watch_fd_events(int fd, short events, void (*ready)(int, void *), void *data) { watch(fd, events, ready, data); }
static void unwatch(int fd) {
    for (size_t i = 0; i < watch_count; i++) {
        if (watches[i].fd == fd) { watches[i] = watches[--watch_count]; return; }
    }
}
void kj_unwatch_fd(int fd) { unwatch(fd); }

static bool watch_active(int fd, uint64_t gen) {
    for (size_t i = 0; i < watch_count; i++) {
        if (watches[i].fd == fd && watches[i].gen == gen) return true;
    }
    return false;
}

// ---- Outputs (for DPI and monitor size queries) ----

typedef struct {
    struct wl_output *output;
    uint32_t name;
    int32_t phys_w, phys_h;
    int32_t mode_w, mode_h;
    int32_t scale;
    float dpi;
} OutputInfo;

static OutputInfo *outputs[MAX_OUTPUTS];

static void update_output_dpi(OutputInfo *o) {
    if (o->phys_w > 0 && o->mode_w > 0) o->dpi = (float)o->mode_w * 25.4f / (float)o->phys_w;
    else o->dpi = 96.0f;
}
static void on_out_geom(void *d, struct wl_output *out, int32_t x, int32_t y, int32_t pw, int32_t ph, int32_t sub, const char *make, const char *model, int32_t tr) {
    OutputInfo *o = d;
    o->phys_w = pw; o->phys_h = ph;
    update_output_dpi(o);
}
static void on_out_mode(void *d, struct wl_output *out, uint32_t flags, int32_t w, int32_t h, int32_t refresh) {
    OutputInfo *o = d;
    if (flags & WL_OUTPUT_MODE_CURRENT) { o->mode_w = w; o->mode_h = h; update_output_dpi(o); }
}
static void on_out_done(void *d, struct wl_output *out) {}
static void on_out_scale(void *d, struct wl_output *out, int32_t factor) {
    OutputInfo *o = d;
    if (o && factor > 0) o->scale = factor;
}
static void on_out_name(void *d, struct wl_output *out, const char *name) {}
static void on_out_desc(void *d, struct wl_output *out, const char *desc) {}
static const struct wl_output_listener output_listener = {on_out_geom, on_out_mode, on_out_done, on_out_scale, on_out_name, on_out_desc};

// ---- Shared Wayland & EGL globals ----

static struct wl_display *display;
static struct wl_compositor *compositor;
static struct xdg_wm_base *wm;
static struct zxdg_decoration_manager_v1 *decorations;
static struct wp_viewporter *viewporter;
static struct wp_fractional_scale_manager_v1 *scales;
static struct wl_seat *seat;
static struct wl_keyboard *keyboard;
static struct wl_pointer *pointer;
static struct wl_touch *touch;
static struct wp_cursor_shape_manager_v1 *shapes;
static struct wp_cursor_shape_device_v1 *shape_device;
static struct wl_data_device_manager *data_manager;
static struct wl_data_device *data_device;
static struct zwp_primary_selection_device_manager_v1 *primary_manager;
static struct zwp_primary_selection_device_v1 *primary_device;
static struct zwp_text_input_manager_v3 *input_manager;
static struct zwp_text_input_v3 *text_input;
static struct xdg_activation_v1 *activation;
static struct ext_background_effect_manager_v1 *bg_effect_mgr;
static uint32_t bg_effect_caps;
static struct xdg_system_bell_v1 *system_bell;
static struct xdg_toplevel_tag_manager_v1 *tag_mgr;

static EGLDisplay egl = EGL_NO_DISPLAY;
static EGLContext context = EGL_NO_CONTEXT;
static EGLConfig egl_config;
static EGLSurface bound_egl_surface = EGL_NO_SURFACE;
static uint32_t preferred_depth = 8; // 8, 10, 16
static pthread_t egl_thread;
static int egl_done_fd = -1;
static int32_t egl_init_err;
static bool egl_pending;
static _Atomic bool egl_done;
static bool gl_ready;
static bool offscreen;
static bool child_ended;

// ---- Per-Window State ----

typedef struct Win {
    uint32_t id;
    struct wl_surface *surface;
    struct xdg_surface *shell_surface;
    struct xdg_toplevel *toplevel;
    struct zxdg_toplevel_decoration_v1 *decoration;
    struct wp_viewport *viewport;
    struct wp_fractional_scale_v1 *frac_scale;
    struct ext_background_effect_surface_v1 *bg_effect;
    struct wl_egl_window *egl_window;
    EGLSurface egl_surface;
    struct wl_callback *frame;
    OutputInfo *output;
    int32_t width, height, next_width, next_height;
    uint32_t scale;
    uint32_t state_bits, next_state_bits;
    bool configured;
    bool csd_active;
    bool blur_on;
    uint32_t pointer_shape;
    bool pointer_hidden;
    int32_t ime_rect[4];
} Win;

static Win *wins[MAX_WINDOWS];
static uint32_t next_win_id = 1;
static Win *cur_win;
static Win *key_win;
static Win *ptr_win;
static Win *dnd_win;
static Win *touch_wins[16];
static int32_t touch_ids[16];
static bool touch_active[16];

static uint32_t serial, pointer_serial;
static double pointer_x, pointer_y;
static bool ime_user_enabled = true;

static struct xkb_context *xkb;
static struct xkb_keymap *keymap, *us_keymap;
static struct xkb_state *keys;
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

static Win *win_by_id(uint32_t id) {
    for (int i = 0; i < MAX_WINDOWS; i++) if (wins[i] && wins[i]->id == id) return wins[i];
    return NULL;
}
static Win *win_by_surface(struct wl_surface *s) {
    if (!s) return NULL;
    for (int i = 0; i < MAX_WINDOWS; i++) if (wins[i] && wins[i]->surface == s) return wins[i];
    return NULL;
}

static int32_t pixels(Win *w, int32_t v) { return ((int64_t)v * w->scale + 60) / 120; }

static void apply_size(Win *w) {
    int32_t pw = pixels(w, w->width), ph = pixels(w, w->height);
    if (pw < 1) pw = 1;
    if (ph < 1) ph = 1;
    if (w->egl_window) wl_egl_window_resize(w->egl_window, pw, ph, 0, 0);
    if (w->viewport) {
        wp_viewport_set_destination(w->viewport, w->width, w->height);
    } else if (w->surface && wl_surface_get_version(w->surface) >= 3 && w->scale >= 120 && w->scale % 120 == 0) {
        wl_surface_set_buffer_scale(w->surface, (int32_t)(w->scale / 120));
    }
    kj_push((KjEvent){.kind = EV_RESIZE, .win = w->id, .a = (uint32_t)pw, .b = (uint32_t)ph, .c = w->scale, .d = (w->state_bits & WIN_FULLSCREEN) ? 1 : 0}, NULL, 0);
}

static void push_state(Win *w) {
    uint32_t bits = w->state_bits | (w->csd_active ? WIN_CSD : 0);
    kj_push((KjEvent){.kind = EV_STATE, .win = w->id, .a = bits}, NULL, 0);
}

// ---- Window listeners ----

static void on_ping(void *d, struct xdg_wm_base *b, uint32_t s) { xdg_wm_base_pong(b, s); }
static const struct xdg_wm_base_listener wm_listener = {on_ping};

static void on_configure(void *d, struct xdg_surface *s, uint32_t id) {
    Win *w = d;
    xdg_surface_ack_configure(s, id);
    int32_t nw = w->next_width > 0 ? w->next_width : w->width;
    int32_t nh = w->next_height > 0 ? w->next_height : w->height;
    bool prev_susp = (w->state_bits & WIN_SUSPENDED) != 0;
    bool next_susp = (w->next_state_bits & WIN_SUSPENDED) != 0;
    bool state_changed = !w->configured || w->state_bits != w->next_state_bits;
    bool size_changed = !w->configured || nw != w->width || nh != w->height || ((w->state_bits ^ w->next_state_bits) & WIN_FULLSCREEN);
    w->width = nw; w->height = nh;
    w->state_bits = w->next_state_bits;
    w->configured = true;
    if (state_changed) push_state(w);
    if (prev_susp != next_susp) kj_push((KjEvent){.kind = EV_VISIBILITY, .win = w->id, .a = next_susp ? 0 : 1}, NULL, 0);
    if (size_changed) apply_size(w);
}
static const struct xdg_surface_listener surface_listener = {on_configure};

static void on_toplevel(void *d, struct xdg_toplevel *t, int32_t width, int32_t height, struct wl_array *states) {
    Win *w = d;
    w->next_width = width; w->next_height = height;
    w->next_state_bits = 0;
    uint32_t *s;
    wl_array_for_each(s, states) {
        if (*s == XDG_TOPLEVEL_STATE_FULLSCREEN) w->next_state_bits |= WIN_FULLSCREEN;
        else if (*s == XDG_TOPLEVEL_STATE_MAXIMIZED) w->next_state_bits |= WIN_MAXIMIZED;
        else if (*s == XDG_TOPLEVEL_STATE_RESIZING) w->next_state_bits |= WIN_RESIZING;
        else if (*s == XDG_TOPLEVEL_STATE_TILED_LEFT || *s == XDG_TOPLEVEL_STATE_TILED_RIGHT ||
                 *s == XDG_TOPLEVEL_STATE_TILED_TOP || *s == XDG_TOPLEVEL_STATE_TILED_BOTTOM) w->next_state_bits |= WIN_TILED;
        else if (*s == XDG_TOPLEVEL_STATE_SUSPENDED) w->next_state_bits |= WIN_SUSPENDED;
    }
}
static void on_close(void *d, struct xdg_toplevel *t) { Win *w = d; kj_push((KjEvent){.kind = EV_CLOSE, .win = w->id}, NULL, 0); }
static void on_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) {}
static void on_wm_caps(void *d, struct xdg_toplevel *t, struct wl_array *c) {}
static const struct xdg_toplevel_listener toplevel_listener = {on_toplevel, on_close, on_bounds, on_wm_caps};

static void on_deco_configure(void *d, struct zxdg_toplevel_decoration_v1 *dec, uint32_t mode) {
    Win *w = d;
    bool csd = mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE;
    if (w->csd_active != csd) {
        w->csd_active = csd;
        if (w->configured) push_state(w);
    }
}
static const struct zxdg_toplevel_decoration_v1_listener deco_listener = {on_deco_configure};

static void on_scale(void *d, struct wp_fractional_scale_v1 *f, uint32_t s) {
    Win *w = d;
    if (!w || s == w->scale || s == 0) return;
    w->scale = s;
    if (w->configured) apply_size(w);
}
static const struct wp_fractional_scale_v1_listener scale_listener = {on_scale};

static void on_surface_enter(void *d, struct wl_surface *s, struct wl_output *o) {
    Win *w = d;
    for (int i = 0; i < MAX_OUTPUTS; i++) {
        if (outputs[i] && outputs[i]->output == o) {
            w->output = outputs[i];
            if (!scales && wl_surface_get_version(s) < 6 && outputs[i]->scale > 0) {
                on_scale(w, NULL, (uint32_t)outputs[i]->scale * 120);
            }
            break;
        }
    }
}
static void on_surface_leave(void *d, struct wl_surface *s, struct wl_output *o) {
    Win *w = d;
    if (w && w->output && w->output->output == o) w->output = NULL;
}
static void on_buffer_scale(void *d, struct wl_surface *s, int32_t factor) {
    Win *w = d;
    if (!scales && w && factor > 0) on_scale(w, NULL, (uint32_t)factor * 120);
}
static void on_buffer_transform(void *d, struct wl_surface *s, uint32_t t) {}
static const struct wl_surface_listener wl_surface_listener_ = {on_surface_enter, on_surface_leave, on_buffer_scale, on_buffer_transform};

static void on_frame(void *d, struct wl_callback *c, uint32_t t) {
    Win *w = d;
    wl_callback_destroy(c);
    if (w && w->frame == c) w->frame = NULL;
}
static const struct wl_callback_listener frame_listener = {on_frame};

static void on_bg_caps(void *d, struct ext_background_effect_manager_v1 *m, uint32_t flags) { bg_effect_caps = flags; }
static const struct ext_background_effect_manager_v1_listener bg_caps_listener = {on_bg_caps};

// ---- Keyboard ----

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
    if (repeat_fd >= 0) timerfd_settime(repeat_fd, 0, &(struct itimerspec){0}, NULL);
}

static void on_key_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *f, struct wl_array *held) {
    serial = s;
    key_win = win_by_surface(f);
    if (key_win) kj_push((KjEvent){.kind = EV_FOCUS, .win = key_win->id, .a = 1}, NULL, 0);
}
static void on_key_leave(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *f) {
    stop_repeat();
    if (compose) xkb_compose_state_reset(compose);
    Win *w = win_by_surface(f);
    if (!w) w = key_win;
    if (w) kj_push((KjEvent){.kind = EV_FOCUS, .win = w->id, .a = 0}, NULL, 0);
    if (key_win == w) key_win = NULL;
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

static void send_key(uint32_t key, uint32_t action) {
    ensure_keymap();
    if (!keys || !key_win) return;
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
            if (len >= (int)sizeof text) len = (int)sizeof text - 1;
            sym = xkb_compose_state_get_one_sym(compose);
            xkb_compose_state_reset(compose);
            break;
        default: break;
        }
    }
    if (!len) {
        if (sym != XKB_KEY_NoSymbol) {
            len = xkb_keysym_to_utf8(sym, text, sizeof text);
            if (len > 0) len--;
        } else {
            len = xkb_state_key_get_utf8(keys, code, text, sizeof text);
            if (len >= (int)sizeof text) len = (int)sizeof text - 1;
        }
    }
    kj_push((KjEvent){.kind = EV_KEY, .win = key_win->id, .a = action, .b = sym,
                      .c = plain_sym(keymap, code, xkb_state_key_get_layout(keys, code)),
                      .d = us_keymap ? plain_sym(us_keymap, code, 0) : 0, .mods = mods, .extra = key},
            text, len > 0 ? len : 0);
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
    if (((before ^ mods) & MOD_CTRL) && ptr_win) {
        kj_push((KjEvent){.kind = EV_MOTION, .win = ptr_win->id, .x = pointer_x * ptr_win->scale / 120, .y = pointer_y * ptr_win->scale / 120, .mods = mods, .a = 1}, NULL, 0);
    }
}
static void on_repeat_info(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay) {
    repeat_rate = rate > 0 ? rate : 0;
    repeat_delay = delay >= 0 ? delay : 0;
}
static const struct wl_keyboard_listener keyboard_listener = {on_keymap, on_key_enter, on_key_leave, on_key, on_mods, on_repeat_info};

uint32_t kj_keysym(const uint8_t *name, size_t len) {
    if (len == 0 || len >= 64) return 0;
    char buf[64];
    memcpy(buf, name, len);
    buf[len] = 0;
    xkb_keysym_t sym = xkb_keysym_from_name(buf, XKB_KEYSYM_CASE_INSENSITIVE);
    return sym == XKB_KEY_NoSymbol ? 0 : (uint32_t)sym;
}

// ---- Pointer ----

static struct { double x, y; int32_t steps_x, steps_y; bool any; } scroll;

static void apply_pointer(Win *w) {
    if (!w || !pointer || !pointer_serial || ptr_win != w || !shapes) return;
    if (w->pointer_hidden) {
        wl_pointer_set_cursor(pointer, pointer_serial, NULL, 0, 0);
        return;
    }
    if (!shape_device) shape_device = wp_cursor_shape_manager_v1_get_pointer(shapes, pointer);
    wp_cursor_shape_device_v1_set_shape(shape_device, pointer_serial, w->pointer_shape);
}
void kj_pointer(uint32_t shape) {
    if (!cur_win) return;
    if (shape == cur_win->pointer_shape && !cur_win->pointer_hidden) return;
    cur_win->pointer_shape = shape;
    if (!egl_pending && !cur_win->pointer_hidden) apply_pointer(cur_win);
}
void kj_pointer_hide(bool hide) {
    if (!cur_win || cur_win->pointer_hidden == hide) return;
    cur_win->pointer_hidden = hide;
    if (!egl_pending) apply_pointer(cur_win);
}

static void motion(wl_fixed_t x, wl_fixed_t y) {
    if (!ptr_win) return;
    pointer_x = wl_fixed_to_double(x); pointer_y = wl_fixed_to_double(y);
    if (ptr_win->pointer_hidden) { ptr_win->pointer_hidden = false; apply_pointer(ptr_win); }
    kj_push((KjEvent){.kind = EV_MOTION, .win = ptr_win->id, .x = pointer_x * ptr_win->scale / 120, .y = pointer_y * ptr_win->scale / 120, .mods = mods}, NULL, 0);
}
static void on_enter(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *f, wl_fixed_t x, wl_fixed_t y) {
    pointer_serial = s;
    ptr_win = win_by_surface(f);
    if (ptr_win) { ptr_win->pointer_hidden = false; apply_pointer(ptr_win); motion(x, y); }
}
static void on_leave(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *f) {
    Win *w = win_by_surface(f);
    if (!w) w = ptr_win;
    if (w) kj_push((KjEvent){.kind = EV_LEAVE, .win = w->id}, NULL, 0);
    if (ptr_win == w) ptr_win = NULL;
}
static void on_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) { motion(x, y); }
static void on_button(void *d, struct wl_pointer *p, uint32_t s, uint32_t t, uint32_t button, uint32_t state) {
    serial = s;
    if (!ptr_win) return;
    if (ptr_win->pointer_hidden) { ptr_win->pointer_hidden = false; apply_pointer(ptr_win); }
    uint32_t n = button == BTN_LEFT ? 0 : button == BTN_MIDDLE ? 1 : button == BTN_RIGHT ? 2 : button == BTN_SIDE ? 8 : button == BTN_EXTRA ? 9 : 99;
    if (n == 99) return;
    kj_push((KjEvent){.kind = EV_BUTTON, .win = ptr_win->id, .a = n, .b = state, .c = t,
                      .x = pointer_x * ptr_win->scale / 120, .y = pointer_y * ptr_win->scale / 120, .mods = mods}, NULL, 0);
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
    if (scroll.any && ptr_win) {
        bool wheel = scroll.steps_x || scroll.steps_y;
        kj_push((KjEvent){.kind = EV_SCROLL, .win = ptr_win->id, .a = wheel, .mods = mods,
                          .x = wheel ? scroll.steps_x / 120.0 : scroll.x * ptr_win->scale / 120,
                          .y = wheel ? scroll.steps_y / 120.0 : scroll.y * ptr_win->scale / 120}, NULL, 0);
    }
    memset(&scroll, 0, sizeof scroll);
}
static const struct wl_pointer_listener pointer_listener = {
    on_enter, on_leave, on_motion, on_button, on_axis, on_pointer_frame, on_axis_source, on_axis_stop, on_axis_step, on_axis_120, on_axis_way,
};

// ---- Touchscreen ----

static int touch_slot(int32_t id, bool create) {
    for (int i = 0; i < 16; i++) if (touch_active[i] && touch_ids[i] == id) return i;
    if (!create) return -1;
    for (int i = 0; i < 16; i++) if (!touch_active[i]) { touch_active[i] = true; touch_ids[i] = id; return i; }
    return -1;
}

static void on_touch_down(void *d, struct wl_touch *t, uint32_t s, uint32_t time, struct wl_surface *surf, int32_t id, wl_fixed_t x, wl_fixed_t y) {
    serial = s;
    Win *w = win_by_surface(surf);
    if (!w) return;
    int slot = touch_slot(id, true);
    if (slot >= 0) touch_wins[slot] = w;
    kj_push((KjEvent){.kind = EV_TOUCH, .win = w->id, .a = 0, .b = (uint32_t)id, .c = time,
                      .x = wl_fixed_to_double(x) * w->scale / 120.0, .y = wl_fixed_to_double(y) * w->scale / 120.0, .mods = mods}, NULL, 0);
}
static void on_touch_up(void *d, struct wl_touch *t, uint32_t s, uint32_t time, int32_t id) {
    serial = s;
    int slot = touch_slot(id, false);
    if (slot < 0) return;
    Win *w = touch_wins[slot];
    touch_active[slot] = false;
    touch_wins[slot] = NULL;
    if (w) kj_push((KjEvent){.kind = EV_TOUCH, .win = w->id, .a = 1, .b = (uint32_t)id, .c = time, .mods = mods}, NULL, 0);
}
static void on_touch_motion(void *d, struct wl_touch *t, uint32_t time, int32_t id, wl_fixed_t x, wl_fixed_t y) {
    int slot = touch_slot(id, false);
    if (slot < 0 || !touch_wins[slot]) return;
    Win *w = touch_wins[slot];
    kj_push((KjEvent){.kind = EV_TOUCH, .win = w->id, .a = 2, .b = (uint32_t)id, .c = time,
                      .x = wl_fixed_to_double(x) * w->scale / 120.0, .y = wl_fixed_to_double(y) * w->scale / 120.0, .mods = mods}, NULL, 0);
}
static void on_touch_frame(void *d, struct wl_touch *t) {}
static void on_touch_cancel(void *d, struct wl_touch *t) {
    for (int i = 0; i < 16; i++) {
        if (touch_active[i] && touch_wins[i]) kj_push((KjEvent){.kind = EV_TOUCH, .win = touch_wins[i]->id, .a = 3, .b = (uint32_t)touch_ids[i]}, NULL, 0);
        touch_active[i] = false; touch_wins[i] = NULL;
    }
}
static void on_touch_shape(void *d, struct wl_touch *t, int32_t id, wl_fixed_t major, wl_fixed_t minor) {}
static void on_touch_orientation(void *d, struct wl_touch *t, int32_t id, wl_fixed_t orient) {}
static const struct wl_touch_listener touch_listener = {on_touch_down, on_touch_up, on_touch_motion, on_touch_frame, on_touch_cancel, on_touch_shape, on_touch_orientation};

// ---- Input method ----

static char *preedit, *commit;
static int32_t preedit_at = -1;
static Win *ime_win;

static void on_input_enter(void *d, struct zwp_text_input_v3 *t, struct wl_surface *s) {
    ime_win = win_by_surface(s);
    if (ime_win) memset(ime_win->ime_rect, 0, sizeof ime_win->ime_rect);
    if (ime_user_enabled) {
        zwp_text_input_v3_enable(t);
        zwp_text_input_v3_set_content_type(t, ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE, ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_TERMINAL);
        zwp_text_input_v3_commit(t);
    }
}
static void on_input_leave(void *d, struct zwp_text_input_v3 *t, struct wl_surface *s) {
    zwp_text_input_v3_disable(t);
    zwp_text_input_v3_commit(t);
    free(preedit); free(commit);
    preedit = commit = NULL;
    preedit_at = -1;
    if (ime_win) kj_push((KjEvent){.kind = EV_PREEDIT, .win = ime_win->id}, NULL, 0);
    ime_win = NULL;
}
static void on_preedit(void *d, struct zwp_text_input_v3 *t, const char *text, int32_t from, int32_t to) {
    free(preedit);
    preedit = text ? strdup(text) : NULL;
    preedit_at = from;
}
static void on_commit(void *d, struct zwp_text_input_v3 *t, const char *text) { free(commit); commit = text ? strdup(text) : NULL; }
static void on_delete(void *d, struct zwp_text_input_v3 *t, uint32_t before, uint32_t after) {}
static void on_input_done(void *d, struct zwp_text_input_v3 *t, uint32_t s) {
    uint32_t wid = ime_win ? ime_win->id : (key_win ? key_win->id : (cur_win ? cur_win->id : 0));
    if (commit) kj_push((KjEvent){.kind = EV_COMMIT, .win = wid}, commit, strlen(commit));
    kj_push((KjEvent){.kind = EV_PREEDIT, .win = wid, .a = preedit_at < 0 ? 0 : preedit_at}, preedit, preedit ? strlen(preedit) : 0);
    free(commit); free(preedit);
    commit = preedit = NULL;
}
static const struct zwp_text_input_v3_listener input_listener = {on_input_enter, on_input_leave, on_preedit, on_commit, on_delete, on_input_done};

void kj_ime_enable(bool on) {
    ime_user_enabled = on;
    if (!text_input || egl_pending) return;
    if (on && ime_win) {
        memset(ime_win->ime_rect, 0, sizeof ime_win->ime_rect);
        zwp_text_input_v3_enable(text_input);
        zwp_text_input_v3_set_content_type(text_input, ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE, ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_TERMINAL);
    } else {
        zwp_text_input_v3_disable(text_input);
    }
    zwp_text_input_v3_commit(text_input);
}

void kj_input_at(int32_t x, int32_t y, int32_t w, int32_t h) {
    if (egl_pending || !cur_win || !text_input || !ime_user_enabled || ime_win != cur_win) return;
    int32_t now[4] = {x, y, w, h};
    if (!memcmp(cur_win->ime_rect, now, sizeof now)) return;
    memcpy(cur_win->ime_rect, now, sizeof now);
    zwp_text_input_v3_set_cursor_rectangle(text_input, x * 120 / (int32_t)cur_win->scale, y * 120 / (int32_t)cur_win->scale,
                                           w * 120 / (int32_t)cur_win->scale, h * 120 / (int32_t)cur_win->scale);
    zwp_text_input_v3_commit(text_input);
}

// ---- Clipboard ----

typedef struct { bool text, utf8, utf8_upper, utf8_string, files; } Offer;
typedef struct { char *text; size_t len; } Source;
typedef struct { char *text; size_t len, at; } Sending;
typedef struct { char *text; size_t len, cap; uint32_t kind, win, primary; struct wl_data_offer *dnd_offer; } Receiving;

static struct wl_data_offer *selection, *drag;
static struct zwp_primary_selection_offer_v1 *primary;

static void drop_offer(struct wl_data_offer *o);

static void note_mime(Offer *o, const char *mime) {
    if (!o || !mime) return;
    if (!strcmp(mime, "text/plain;charset=utf-8")) o->utf8 = true;
    else if (!strcmp(mime, "text/plain;charset=UTF-8")) o->utf8_upper = true;
    else if (!strcmp(mime, "UTF8_STRING")) o->utf8_string = true;
    else if (!strcmp(mime, "text/plain")) o->text = true;
    else if (!strcmp(mime, "text/uri-list")) o->files = true;
}
static const char *pick_text_mime(const Offer *o) {
    if (!o) return NULL;
    if (o->utf8) return "text/plain;charset=utf-8";
    if (o->utf8_upper) return "text/plain;charset=UTF-8";
    if (o->utf8_string) return "UTF8_STRING";
    if (o->text) return "text/plain";
    return NULL;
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
        if (r->len >= (256u << 20)) break;
        if (r->cap - r->len < 65536) {
            size_t next_cap = r->cap ? r->cap * 2 : 131072;
            if (next_cap > (256u << 20)) next_cap = (256u << 20);
            char *next = realloc(r->text, next_cap);
            if (!next) break;
            r->text = next;
            r->cap = next_cap;
        }
        ssize_t n = read(fd, r->text + r->len, r->cap - r->len);
        if (n > 0) { r->len += (size_t)n; continue; }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        break;
    }
    if (r->dnd_offer) {
        if (wl_data_offer_get_version(r->dnd_offer) >= 3) wl_data_offer_finish(r->dnd_offer);
        if (r->dnd_offer != selection) drop_offer(r->dnd_offer);
    }
    KjEvent ev = {.kind = r->kind, .win = r->win, .a = r->primary, .text_len = (uint32_t)(r->len > UINT32_MAX ? UINT32_MAX : r->len)};
    kj_push_owned(ev, r->text);
    unwatch(fd);
    close(fd);
    free(r);
}
static int receive(uint32_t kind, uint32_t win, uint32_t is_primary, struct wl_data_offer *dnd_offer, int *write_end) {
    int p[2];
    if (pipe2(p, O_CLOEXEC)) return -1;
    fcntl(p[0], F_SETFL, O_NONBLOCK);
    Receiving *r = calloc(1, sizeof *r);
    if (!r) { close(p[0]); close(p[1]); return -1; }
    r->kind = kind; r->win = win; r->primary = is_primary; r->dnd_offer = dnd_offer;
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
    if (drag && drag != o && drag != selection) drop_offer(drag);
    drag = o;
    dnd_win = win_by_surface(f);
    if (!o) return;
    Offer *mimes = wl_data_offer_get_user_data(o);
    const char *mime = (mimes && mimes->files) ? "text/uri-list" : pick_text_mime(mimes);
    wl_data_offer_accept(o, s, mime);
    if (wl_data_offer_get_version(o) >= 3) {
        uint32_t act = mime ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY : WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
        wl_data_offer_set_actions(o, act, act);
    }
}
static void on_drag_leave(void *d, struct wl_data_device *v) { if (drag != selection) drop_offer(drag); drag = NULL; dnd_win = NULL; }
static void on_drag_motion(void *d, struct wl_data_device *v, uint32_t t, wl_fixed_t x, wl_fixed_t y) {}
static void on_drop(void *d, struct wl_data_device *v) {
    struct wl_data_offer *o = drag;
    drag = NULL;
    if (!o) return;
    Offer *mimes = wl_data_offer_get_user_data(o);
    uint32_t wid = dnd_win ? dnd_win->id : (cur_win ? cur_win->id : 0);
    const char *mime = (mimes && mimes->files) ? "text/uri-list" : pick_text_mime(mimes);
    int to = -1;
    if (mime && receive(mimes->files ? EV_DROP : EV_PASTE, wid, 0, o, &to) >= 0) {
        wl_data_offer_receive(o, mime, to);
        close(to);
        return;
    }
    if (wl_data_offer_get_version(o) >= 3) wl_data_offer_finish(o);
    if (o != selection) drop_offer(o);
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

bool kj_paste(bool from_primary) {
    if (egl_pending || !cur_win) return false;
    Offer *mimes = from_primary ? (primary ? zwp_primary_selection_offer_v1_get_user_data(primary) : NULL) : (selection ? wl_data_offer_get_user_data(selection) : NULL);
    const char *mime = pick_text_mime(mimes);
    if (!mime) return false;
    int to;
    if (receive(EV_PASTE, cur_win->id, from_primary, NULL, &to) < 0) return false;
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

// ---- Registry & Seat ----

static void on_seat_caps(void *d, struct wl_seat *s, uint32_t caps) {
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !keyboard) { keyboard = wl_seat_get_keyboard(s); wl_keyboard_add_listener(keyboard, &keyboard_listener, NULL); }
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !pointer) { pointer = wl_seat_get_pointer(s); wl_pointer_add_listener(pointer, &pointer_listener, NULL); }
    if ((caps & WL_SEAT_CAPABILITY_TOUCH) && !touch) { touch = wl_seat_get_touch(s); wl_touch_add_listener(touch, &touch_listener, NULL); }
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
    BIND(system_bell, xdg_system_bell_v1, 1)
    BIND(tag_mgr, xdg_toplevel_tag_manager_v1, 1)
    if (!bg_effect_mgr && !strcmp(kind, ext_background_effect_manager_v1_interface.name)) {
        bg_effect_mgr = wl_registry_bind(r, name, &ext_background_effect_manager_v1_interface, 1);
        ext_background_effect_manager_v1_add_listener(bg_effect_mgr, &bg_caps_listener, NULL);
        return;
    }
    if (!strcmp(kind, wl_output_interface.name)) {
        for (int i = 0; i < MAX_OUTPUTS; i++) {
            if (!outputs[i]) {
                OutputInfo *o = calloc(1, sizeof *o);
                o->name = name; o->dpi = 96.0f;
                o->output = wl_registry_bind(r, name, &wl_output_interface, least(v, 4));
                wl_output_add_listener(o->output, &output_listener, o);
                outputs[i] = o;
                break;
            }
        }
    }
}
static void on_global_gone(void *d, struct wl_registry *r, uint32_t name) {
    for (int i = 0; i < MAX_OUTPUTS; i++) {
        if (outputs[i] && outputs[i]->name == name) {
            for (int k = 0; k < MAX_WINDOWS; k++) if (wins[k] && wins[k]->output == outputs[i]) wins[k]->output = NULL;
            wl_output_destroy(outputs[i]->output);
            free(outputs[i]);
            outputs[i] = NULL;
            break;
        }
    }
}
static const struct wl_registry_listener registry_listener = {on_global, on_global_gone};

static void on_signal(int fd, void *data) {
    struct signalfd_siginfo s;
    while (read(fd, &s, sizeof s) == sizeof s) {
        if (s.ssi_signo == SIGCHLD) { child_ended = true; kj_reap_notifies(); }
        else if (s.ssi_signo == SIGUSR1) kj_push((KjEvent){.kind = EV_SIGNAL, .a = 1}, NULL, 0);
        else if (s.ssi_signo == SIGUSR2) kj_push((KjEvent){.kind = EV_SIGNAL, .a = 2}, NULL, 0);
        else if (s.ssi_signo == SIGHUP) kj_push((KjEvent){.kind = EV_SIGNAL, .a = 3}, NULL, 0);
        else if (s.ssi_signo == SIGTERM || s.ssi_signo == SIGINT) kj_push((KjEvent){.kind = EV_SIGNAL, .a = 4}, NULL, 0);
    }
}

// With `ends`, the signals SIGTERM and SIGINT arrive as events, so that the window can end its programs and remove its socket.
void kj_start(bool ends) {
    // These name the window that started this one.
    unsetenv("KAIJU_SOCKET");
    unsetenv("KAIJU_PANE");
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGCHLD); sigaddset(&set, SIGUSR1); sigaddset(&set, SIGUSR2); sigaddset(&set, SIGHUP);
    if (ends) { sigaddset(&set, SIGTERM); sigaddset(&set, SIGINT); }
    sigprocmask(SIG_BLOCK, &set, NULL);
    signal(SIGPIPE, SIG_IGN);
    int sfd = signalfd(-1, &set, SFD_NONBLOCK | SFD_CLOEXEC);
    if (sfd >= 0) kj_watch_fd(sfd, on_signal, NULL);
    kj_picture_start();
}

static bool seat_initialized = false;

bool kj_connect(void) {
    if (display) return true;
    display = wl_display_connect(NULL);
    if (!display) return false;
    repeat_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (repeat_fd >= 0) kj_watch_fd(repeat_fd, on_repeat, NULL);
    wl_registry_add_listener(wl_display_get_registry(display), &registry_listener, NULL);
    wl_display_roundtrip(display);
    if (wm) xdg_wm_base_add_listener(wm, &wm_listener, NULL);
    if (seat && !seat_initialized) {
        seat_initialized = true;
        wl_seat_add_listener(seat, &seat_listener, NULL);
        if (data_manager) { data_device = wl_data_device_manager_get_data_device(data_manager, seat); wl_data_device_add_listener(data_device, &data_listener, NULL); }
        if (primary_manager) { primary_device = zwp_primary_selection_device_manager_v1_get_device(primary_manager, seat); zwp_primary_selection_device_v1_add_listener(primary_device, &primary_listener, NULL); }
        if (input_manager) { text_input = zwp_text_input_manager_v3_get_text_input(input_manager, seat); zwp_text_input_v3_add_listener(text_input, &input_listener, NULL); }
        wl_display_roundtrip(display);
    }
    return compositor && wm && seat;
}

void kj_surface_depth(uint32_t bits) { preferred_depth = bits; }

static bool make_context(EGLConfig config) {
    const int versions[][2] = {{4, 3}, {3, 3}};
    for (int i = 0; i < 2 && context == EGL_NO_CONTEXT; i++) {
        EGLint want[] = {EGL_CONTEXT_MAJOR_VERSION, versions[i][0], EGL_CONTEXT_MINOR_VERSION, versions[i][1], EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
        context = eglCreateContext(egl, config, EGL_NO_CONTEXT, want);
    }
    return context != EGL_NO_CONTEXT;
}

static bool choose_with_bits(EGLConfig *config, EGLint kind, EGLint rgb, EGLint alpha) {
    EGLint want[] = {EGL_SURFACE_TYPE, kind, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_SAMPLES, 0, EGL_RED_SIZE, rgb, EGL_GREEN_SIZE, rgb, EGL_BLUE_SIZE, rgb, EGL_ALPHA_SIZE, alpha, EGL_NONE};
    EGLConfig all[128];
    EGLint n = 0;
    if (!eglChooseConfig(egl, want, all, 128, &n) || n < 1) return false;
    *config = all[0];
    for (EGLint i = 0; i < n; i++) {
        EGLint r = 0, a = 0;
        eglGetConfigAttrib(egl, all[i], EGL_RED_SIZE, &r);
        eglGetConfigAttrib(egl, all[i], EGL_ALPHA_SIZE, &a);
        if (r == rgb && a == alpha) { *config = all[i]; break; }
    }
    return true;
}

static bool choose(EGLConfig *config, EGLint kind) {
    if (!eglInitialize(egl, NULL, NULL) || !eglBindAPI(EGL_OPENGL_API)) return false;
    if (preferred_depth == 16 && choose_with_bits(config, kind, 16, 16)) return true;
    if ((preferred_depth == 10 || preferred_depth == 16) && choose_with_bits(config, kind, 10, 2)) return true;
    if (choose_with_bits(config, kind, 8, 8)) return true;
    return choose_with_bits(config, kind, 8, 0);
}

static void *egl_init_worker(void *arg) {
    (void)arg;
    egl = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, display, NULL);
    if (egl == EGL_NO_DISPLAY || !choose(&egl_config, EGL_WINDOW_BIT)) egl_init_err = 1;
    else if (!make_context(egl_config)) egl_init_err = 2;
    else egl_init_err = 0;
    atomic_store_explicit(&egl_done, true, memory_order_release);
    if (egl_done_fd >= 0) { uint64_t one = 1; if (write(egl_done_fd, &one, sizeof one) < 0) {} }
    return NULL;
}

static Win *alloc_win(int32_t w, int32_t h) {
    int slot = -1;
    for (int i = 0; i < MAX_WINDOWS; i++) if (!wins[i]) { slot = i; break; }
    if (slot < 0) return NULL;
    Win *win = calloc(1, sizeof *win);
    win->id = next_win_id++;
    if (win->id == 0) win->id = next_win_id++;
    win->width = w > 0 ? w : 960;
    win->height = h > 0 ? h : 600;
    win->scale = 120;
    win->pointer_shape = 9;
    wins[slot] = win;
    return win;
}

static bool init_wl_window(Win *win, const char *name, const char *id, const char *tag, uint32_t csd_pref, bool maximized, bool fullscreen) {
    win->surface = wl_compositor_create_surface(compositor);
    wl_surface_add_listener(win->surface, &wl_surface_listener_, win);
    if (viewporter) win->viewport = wp_viewporter_get_viewport(viewporter, win->surface);
    if (scales && win->viewport) {
        win->frac_scale = wp_fractional_scale_manager_v1_get_fractional_scale(scales, win->surface);
        wp_fractional_scale_v1_add_listener(win->frac_scale, &scale_listener, win);
    }
    win->shell_surface = xdg_wm_base_get_xdg_surface(wm, win->surface);
    xdg_surface_add_listener(win->shell_surface, &surface_listener, win);
    win->toplevel = xdg_surface_get_toplevel(win->shell_surface);
    xdg_toplevel_add_listener(win->toplevel, &toplevel_listener, win);
    xdg_toplevel_set_title(win->toplevel, name);
    xdg_toplevel_set_app_id(win->toplevel, id);
    if (tag && *tag && tag_mgr) xdg_toplevel_tag_manager_v1_set_toplevel_tag(tag_mgr, win->toplevel, tag);
    if (decorations) {
        win->decoration = zxdg_decoration_manager_v1_get_toplevel_decoration(decorations, win->toplevel);
        zxdg_toplevel_decoration_v1_add_listener(win->decoration, &deco_listener, win);
        if (csd_pref == 1) zxdg_toplevel_decoration_v1_set_mode(win->decoration, ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
        else if (csd_pref == 0) zxdg_toplevel_decoration_v1_set_mode(win->decoration, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    } else if (csd_pref != 2) {
        win->csd_active = true;
    }
    if (maximized) xdg_toplevel_set_maximized(win->toplevel);
    if (fullscreen) xdg_toplevel_set_fullscreen(win->toplevel, NULL);
    const char *token = getenv("XDG_ACTIVATION_TOKEN");
    if (activation && token && !wins[1]) xdg_activation_v1_activate(activation, token, win->surface);
    wl_surface_commit(win->surface);
    wl_display_flush(display);
    while (!win->configured) if (wl_display_dispatch(display) < 0) return false;
    wl_display_flush(display);
    return true;
}

static bool attach_win_egl(Win *win) {
    int32_t pw = pixels(win, win->width), ph = pixels(win, win->height);
    win->egl_window = wl_egl_window_create(win->surface, pw > 0 ? pw : 1, ph > 0 ? ph : 1);
    win->egl_surface = eglCreatePlatformWindowSurface(egl, egl_config, win->egl_window, NULL);
    if (win->egl_surface == EGL_NO_SURFACE) return false;
    if (!eglMakeCurrent(egl, win->egl_surface, win->egl_surface, context)) return false;
    bound_egl_surface = win->egl_surface;
    eglSwapInterval(egl, 0);
    return true;
}

// Initialize EGL synchronously for server mode (before any windows exist).
int32_t kj_init_gl_headless(void) {
    if (gl_ready) return 0;
    egl = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, display, NULL);
    if (egl == EGL_NO_DISPLAY || !choose(&egl_config, EGL_WINDOW_BIT)) return 1;
    if (!make_context(egl_config)) return 2;
    gl_ready = true;
    return 0;
}

void kj_win_destroy(uint32_t id);

// Create a new window (for server mode or multi-window). Returns win_id (0 on failure).
uint32_t kj_win_create(const uint8_t *title, size_t title_len, const uint8_t *app_id, size_t app_len,
                       const uint8_t *tag, size_t tag_len, int32_t w, int32_t h,
                       uint32_t csd_pref, bool maximized, bool fullscreen) {
    if (!gl_ready && kj_init_gl_headless() != 0) return 0;
    Win *win = alloc_win(w, h);
    if (!win) return 0;
    char *name = strndup((const char *)title, title_len);
    char *id = strndup((const char *)app_id, app_len);
    char *t = tag_len ? strndup((const char *)tag, tag_len) : NULL;
    bool ok = init_wl_window(win, name, id, t, csd_pref, maximized, fullscreen);
    free(name); free(id); free(t);
    if (!ok || !attach_win_egl(win)) {
        kj_win_destroy(win->id);
        return 0;
    }
    cur_win = win;
    return win->id;
}

void kj_win_destroy(uint32_t id) {
    Win *w = win_by_id(id);
    if (!w) return;
    for (int i = 0; i < MAX_WINDOWS; i++) if (wins[i] == w) { wins[i] = NULL; break; }
    if (key_win == w) { stop_repeat(); key_win = NULL; }
    if (ptr_win == w) ptr_win = NULL;
    if (dnd_win == w) dnd_win = NULL;
    if (ime_win == w) ime_win = NULL;
    for (int i = 0; i < 16; i++) if (touch_wins[i] == w) { touch_wins[i] = NULL; touch_active[i] = false; }
    if (bound_egl_surface == w->egl_surface) {
        eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        bound_egl_surface = EGL_NO_SURFACE;
    }
    if (w->egl_surface != EGL_NO_SURFACE) eglDestroySurface(egl, w->egl_surface);
    if (w->egl_window) wl_egl_window_destroy(w->egl_window);
    if (w->frame) wl_callback_destroy(w->frame);
    if (w->bg_effect) ext_background_effect_surface_v1_destroy(w->bg_effect);
    if (w->decoration) zxdg_toplevel_decoration_v1_destroy(w->decoration);
    if (w->frac_scale) wp_fractional_scale_v1_destroy(w->frac_scale);
    if (w->viewport) wp_viewport_destroy(w->viewport);
    if (w->toplevel) xdg_toplevel_destroy(w->toplevel);
    if (w->shell_surface) xdg_surface_destroy(w->shell_surface);
    if (w->surface) wl_surface_destroy(w->surface);
    if (cur_win == w) {
        cur_win = NULL;
        for (int i = 0; i < MAX_WINDOWS; i++) if (wins[i]) { cur_win = wins[i]; break; }
    }
    free(w);
    if (display) wl_display_flush(display);
}

bool kj_win_use(uint32_t id) {
    Win *w = win_by_id(id);
    if (!w) return false;
    cur_win = w;
    if (gl_ready && !offscreen && w->egl_surface != EGL_NO_SURFACE && bound_egl_surface != w->egl_surface) {
        if (!eglMakeCurrent(egl, w->egl_surface, w->egl_surface, context)) return false;
        bound_egl_surface = w->egl_surface;
    }
    return true;
}

int32_t kj_finish_gl(void);

// Standalone fast-startup surface creation (background EGL init).
static uint32_t open_csd_pref = 0;
static bool open_maximized = false;
static bool open_fullscreen = false;
static char open_tag[128] = "";

void kj_open_options(uint32_t csd_pref, bool maximized, bool fullscreen, const uint8_t *tag, size_t tag_len) {
    open_csd_pref = csd_pref;
    open_maximized = maximized;
    open_fullscreen = fullscreen;
    if (tag_len > 0 && tag_len < sizeof open_tag) { memcpy(open_tag, tag, tag_len); open_tag[tag_len] = 0; }
    else open_tag[0] = 0;
}

int32_t kj_open_surface(const uint8_t *title, size_t title_len, const uint8_t *app_id, size_t app_len, int32_t w, int32_t h) {
    Win *win = alloc_win(w, h);
    if (!win) return 3;
    cur_win = win;
    char *name = strndup((const char *)title, title_len), *id = strndup((const char *)app_id, app_len);
    bool ok = init_wl_window(win, name, id, open_tag, open_csd_pref, open_maximized, open_fullscreen);
    free(name); free(id);
    if (!ok) { kj_win_destroy(win->id); return 3; }

    egl_done_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    atomic_store_explicit(&egl_done, false, memory_order_relaxed);
    egl_init_err = 0;
    gl_ready = false;
    if (egl_done_fd >= 0 && pthread_create(&egl_thread, NULL, egl_init_worker, NULL) == 0) {
        egl_pending = true;
        return 0;
    }
    if (egl_done_fd >= 0) { close(egl_done_fd); egl_done_fd = -1; }
    egl_init_worker(NULL);
    return kj_finish_gl();
}

static int32_t finish_offscreen_gl(void) {
    egl = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    EGLConfig config;
    if (egl == EGL_NO_DISPLAY || !choose(&config, EGL_PBUFFER_BIT)) return 1;
    if (!make_context(config)) return 2;
    if (!eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) return 4;
    gl_ready = true;
    return 0;
}

int32_t kj_finish_gl(void) {
    if (gl_ready) return 0;
    if (offscreen) return finish_offscreen_gl();
    if (egl_pending) { pthread_join(egl_thread, NULL); egl_pending = false; }
    if (egl_done_fd >= 0) { close(egl_done_fd); egl_done_fd = -1; }
    if (egl_init_err != 0) return egl_init_err;
    if (!cur_win || !attach_win_egl(cur_win)) return 4;
    gl_ready = true;
    return 0;
}

int32_t kj_open(const uint8_t *title, size_t title_len, const uint8_t *app_id, size_t app_len, int32_t w, int32_t h) {
    int32_t r = kj_open_surface(title, title_len, app_id, app_len, w, h);
    if (r != 0) return r;
    return kj_finish_gl();
}

// A window without a screen. `kj_finish_gl` starts the graphics driver for it, and only a picture needs the driver.
int32_t kj_open_offscreen(int32_t w, int32_t h, uint32_t s) {
    offscreen = true;
    Win *win = alloc_win(w, h);
    if (!win) return 1;
    win->scale = s;
    cur_win = win;
    return 0;
}

void kj_size(int32_t *w, int32_t *h, uint32_t *s) {
    if (!cur_win) { *w = 960; *h = 600; *s = 120; return; }
    *w = pixels(cur_win, cur_win->width);
    *h = pixels(cur_win, cur_win->height);
    *s = cur_win->scale;
}

void kj_win_metrics(float *dpi, uint32_t *screen_w, uint32_t *screen_h, uint32_t *state_bits) {
    OutputInfo *o = (cur_win && cur_win->output) ? cur_win->output : NULL;
    if (!o) for (int i = 0; i < MAX_OUTPUTS; i++) if (outputs[i]) { o = outputs[i]; break; }
    *dpi = o ? o->dpi : 96.0f;
    *screen_w = (o && o->mode_w > 0) ? (uint32_t)o->mode_w : 1920;
    *screen_h = (o && o->mode_h > 0) ? (uint32_t)o->mode_h : 1080;
    *state_bits = cur_win ? (cur_win->state_bits | (cur_win->csd_active ? WIN_CSD : 0)) : 0;
}

// ---- Main wait loop ----

typedef struct { int32_t fd; uint32_t want_write, ready; } KjPty;

uint32_t kj_wait(KjPty *ptys, size_t pty_count, int32_t timeout) {
    static struct pollfd *fds;
    static size_t room;
    size_t n = watch_count, first = 1 + pty_count * 2;
    if (room < first + n) {
        size_t next_room = first + n + 16;
        struct pollfd *next_fds = realloc(fds, next_room * sizeof *fds);
        if (!next_fds) return 0;
        fds = next_fds;
        room = next_room;
    }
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
    Watch now[MAX_WATCHES];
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
    if (got > 0) {
        for (size_t i = 0; i < n; i++) {
            if (fds[first + i].revents && watch_active(now[i].fd, now[i].gen)) {
                now[i].ready(now[i].fd, now[i].data);
            }
        }
    }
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

uint32_t kj_current_win_id(void) { return cur_win ? cur_win->id : 0; }

bool kj_frame_ready(void) { return offscreen || (gl_ready && cur_win && cur_win->configured && !cur_win->frame); }

bool kj_win_frame_ready(uint32_t id) {
    if (offscreen) return true;
    Win *w = win_by_id(id);
    return gl_ready && w && w->configured && !w->frame;
}

void kj_swap(void) {
    if (offscreen || !cur_win) return;
    cur_win->frame = wl_surface_frame(cur_win->surface);
    wl_callback_add_listener(cur_win->frame, &frame_listener, cur_win);
    eglSwapBuffers(egl, cur_win->egl_surface);
}

void *kj_gl(const char *name) { return eglGetProcAddress(name); }

// ---- Window requests to compositor ----

// Copy valid UTF-8 truncated cleanly on a character boundary (Wayland requires valid UTF-8 strings).
static char *dup_valid_utf8(const uint8_t *src, size_t len, size_t max_len) {
    if (!src) return strdup("");
    if (len > max_len) len = max_len;
    char *out = malloc(len + 1);
    if (!out) return NULL;
    size_t i = 0, w = 0;
    while (i < len) {
        uint8_t b = src[i];
        if (b == 0) break;
        if (b < 0x80) { out[w++] = (char)b; i += 1; continue; }
        if (b >= 0xc2 && b <= 0xdf && i + 1 < len && (src[i + 1] & 0xc0) == 0x80) {
            out[w++] = (char)b; out[w++] = (char)src[i + 1]; i += 2; continue;
        }
        if (b >= 0xe0 && b <= 0xef && i + 2 < len && (src[i + 1] & 0xc0) == 0x80 && (src[i + 2] & 0xc0) == 0x80) {
            uint32_t cp = ((uint32_t)(b & 0x0f) << 12) | ((uint32_t)(src[i + 1] & 0x3f) << 6) | (uint32_t)(src[i + 2] & 0x3f);
            if (cp >= 0x800 && !(cp >= 0xd800 && cp <= 0xdfff)) {
                out[w++] = (char)b; out[w++] = (char)src[i + 1]; out[w++] = (char)src[i + 2]; i += 3; continue;
            }
        }
        if (b >= 0xf0 && b <= 0xf4 && i + 3 < len && (src[i + 1] & 0xc0) == 0x80 && (src[i + 2] & 0xc0) == 0x80 && (src[i + 3] & 0xc0) == 0x80) {
            uint32_t cp = ((uint32_t)(b & 0x07) << 18) | ((uint32_t)(src[i + 1] & 0x3f) << 12) | ((uint32_t)(src[i + 2] & 0x3f) << 6) | (uint32_t)(src[i + 3] & 0x3f);
            if (cp >= 0x10000 && cp <= 0x10ffff) {
                out[w++] = (char)b; out[w++] = (char)src[i + 1]; out[w++] = (char)src[i + 2]; out[w++] = (char)src[i + 3]; i += 4; continue;
            }
        }
        i++;
    }
    out[w] = 0;
    return out;
}

void kj_title(const uint8_t *title, size_t len) {
    if (!cur_win || !cur_win->toplevel || egl_pending) return;
    char *t = dup_valid_utf8(title, len, 1024);
    if (!t) return;
    xdg_toplevel_set_title(cur_win->toplevel, t);
    free(t);
}
void kj_set_app_id(const uint8_t *app_id, size_t len) {
    if (!cur_win || !cur_win->toplevel || egl_pending) return;
    char *id = dup_valid_utf8(app_id, len, 512);
    if (!id) return;
    xdg_toplevel_set_app_id(cur_win->toplevel, id);
    free(id);
}
void kj_set_tag(const uint8_t *tag, size_t len) {
    if (!cur_win || !cur_win->toplevel || !tag_mgr || egl_pending) return;
    char *t = dup_valid_utf8(tag, len, 512);
    if (!t) return;
    xdg_toplevel_tag_manager_v1_set_toplevel_tag(tag_mgr, cur_win->toplevel, t);
    free(t);
}
void kj_fullscreen(bool on) {
    if (!cur_win || !cur_win->toplevel || egl_pending) return;
    if (on) xdg_toplevel_set_fullscreen(cur_win->toplevel, NULL);
    else xdg_toplevel_unset_fullscreen(cur_win->toplevel);
}
void kj_maximize(bool on) {
    if (!cur_win || !cur_win->toplevel || egl_pending) return;
    if (on) xdg_toplevel_set_maximized(cur_win->toplevel);
    else xdg_toplevel_unset_maximized(cur_win->toplevel);
}
void kj_minimize(void) {
    if (!cur_win || !cur_win->toplevel || egl_pending) return;
    xdg_toplevel_set_minimized(cur_win->toplevel);
}
void kj_win_move(void) {
    if (!cur_win || !cur_win->toplevel || !seat || egl_pending) return;
    xdg_toplevel_move(cur_win->toplevel, seat, serial);
}
void kj_win_resize_edge(uint32_t edge) {
    if (!cur_win || !cur_win->toplevel || !seat || egl_pending) return;
    xdg_toplevel_resize(cur_win->toplevel, seat, serial, edge);
}
void kj_win_resize_request(int32_t pix_w, int32_t pix_h) {
    if (!cur_win || egl_pending || pix_w < 16 || pix_h < 16) return;
    if (cur_win->state_bits & (WIN_FULLSCREEN | WIN_MAXIMIZED | WIN_TILED)) return;
    int32_t sc = cur_win->scale > 0 ? (int32_t)cur_win->scale : 120;
    int32_t lw = (int32_t)(((int64_t)pix_w * 120 + sc / 2) / sc);
    int32_t lh = (int32_t)(((int64_t)pix_h * 120 + sc / 2) / sc);
    if (lw < 1) lw = 1;
    if (lh < 1) lh = 1;
    if (lw == cur_win->width && lh == cur_win->height) return;
    cur_win->width = lw; cur_win->height = lh;
    apply_size(cur_win);
}

void kj_opaque(bool on) {
    if (!cur_win || !cur_win->surface || egl_pending) return;
    if (!on) { wl_surface_set_opaque_region(cur_win->surface, NULL); return; }
    struct wl_region *all = wl_compositor_create_region(compositor);
    wl_region_add(all, 0, 0, INT32_MAX, INT32_MAX);
    wl_surface_set_opaque_region(cur_win->surface, all);
    wl_region_destroy(all);
}

void kj_blur(bool on) {
    if (!cur_win || !cur_win->surface || !bg_effect_mgr || egl_pending) return;
    if (!(bg_effect_caps & EXT_BACKGROUND_EFFECT_MANAGER_V1_CAPABILITY_BLUR)) return;
    if (on == cur_win->blur_on) return;
    cur_win->blur_on = on;
    if (on) {
        if (!cur_win->bg_effect) cur_win->bg_effect = ext_background_effect_manager_v1_get_background_effect(bg_effect_mgr, cur_win->surface);
        struct wl_region *r = wl_compositor_create_region(compositor);
        wl_region_add(r, 0, 0, INT32_MAX, INT32_MAX);
        ext_background_effect_surface_v1_set_blur_region(cur_win->bg_effect, r);
        wl_region_destroy(r);
    } else if (cur_win->bg_effect) {
        ext_background_effect_surface_v1_set_blur_region(cur_win->bg_effect, NULL);
    }
}

void kj_system_bell(void) {
    if (!system_bell || egl_pending) return;
    xdg_system_bell_v1_ring(system_bell, cur_win ? cur_win->surface : NULL);
}

bool kj_has_activation(void) { return activation != NULL; }

static void on_token(void *d, struct xdg_activation_token_v1 *t, const char *token) {
    uint32_t wid = (uint32_t)(uintptr_t)d;
    Win *w = win_by_id(wid);
    if (w && w->surface && activation) xdg_activation_v1_activate(activation, token, w->surface);
    xdg_activation_token_v1_destroy(t);
}
static const struct xdg_activation_token_v1_listener token_listener = {on_token};

void kj_urgent(void) {
    if (!activation || !cur_win || !cur_win->surface || egl_pending) return;
    struct xdg_activation_token_v1 *t = xdg_activation_v1_get_activation_token(activation);
    xdg_activation_token_v1_add_listener(t, &token_listener, (void *)(uintptr_t)cur_win->id);
    xdg_activation_token_v1_set_surface(t, cur_win->surface);
    xdg_activation_token_v1_commit(t);
}

void kj_activate_token(const uint8_t *token, size_t len) {
    if (!activation || !cur_win || !cur_win->surface || len == 0 || egl_pending) return;
    char *tok = strndup((const char *)token, len);
    if (!tok) return;
    xdg_activation_v1_activate(activation, tok, cur_win->surface);
    free(tok);
}

void kj_close(void) {
    kj_ctl_stop();
    kj_server_stop();
    if (egl_pending) { pthread_join(egl_thread, NULL); egl_pending = false; }
    if (egl_done_fd >= 0) { close(egl_done_fd); egl_done_fd = -1; }
    free(pending_keymap); pending_keymap = NULL; pending_keymap_len = 0; pending_keymap_dirty = false;
    for (int i = 0; i < MAX_WINDOWS; i++) if (wins[i]) kj_win_destroy(wins[i]->id);
    kj_gl_clear_cache();
    if (egl != EGL_NO_DISPLAY) {
        eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (context != EGL_NO_CONTEXT) { eglDestroyContext(egl, context); context = EGL_NO_CONTEXT; }
        eglTerminate(egl);
        egl = EGL_NO_DISPLAY;
    }
    if (display) { wl_display_flush(display); wl_display_disconnect(display); display = NULL; }
    gl_ready = false;
}
