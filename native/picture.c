// Pictures: the background of the window, PNG data from programs, and screenshots.
#define GL_GLEXT_PROTOTYPES
#include "shim.h"
#include <GL/gl.h>
#include <GL/glext.h>
#include <errno.h>
#include <fcntl.h>
#include <png.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <turbojpeg.h>
#include <unistd.h>
#include <webp/decode.h>

#define MAX_IMG_DIM 16384u
#define MAX_IMG_PIXELS (64ull * 1024ull * 1024ull) // 256 MiB max decoded RGBA

typedef struct { char *path; uint32_t win, tag, w, h; uint8_t *pixels; } Picture;
static int done[2] = {-1, -1};

static bool img_dims_ok(int64_t w, int64_t h) {
    return w > 0 && h > 0 && (uint64_t)w <= MAX_IMG_DIM && (uint64_t)h <= MAX_IMG_DIM
        && (uint64_t)w * (uint64_t)h <= MAX_IMG_PIXELS;
}

static uint8_t *decode_png(const uint8_t *data, size_t len, uint32_t *w, uint32_t *h) {
    png_image p = {.version = PNG_IMAGE_VERSION};
    if (!png_image_begin_read_from_memory(&p, data, len)) return NULL;
    p.format = PNG_FORMAT_RGBA;
    if (!img_dims_ok(p.width, p.height)) { png_image_free(&p); return NULL; }
    uint8_t *to = malloc(PNG_IMAGE_SIZE(p));
    if (!to || !png_image_finish_read(&p, NULL, to, 0, NULL)) { free(to); png_image_free(&p); return NULL; }
    *w = p.width; *h = p.height;
    return to;
}

static uint8_t *decode_jpeg(const uint8_t *data, size_t len, uint32_t *w, uint32_t *h) {
    tjhandle t = tjInitDecompress();
    int iw = 0, ih = 0, sub = 0, space = 0;
    uint8_t *to = NULL;
    if (t && !tjDecompressHeader3(t, data, len, &iw, &ih, &sub, &space) && img_dims_ok(iw, ih)) {
        // Zero-initialize so truncated JPEGs never display uninitialized heap bytes.
        to = calloc((size_t)iw * (size_t)ih, 4);
        if (to) {
            if (tjDecompress2(t, data, len, to, iw, 0, ih, TJPF_RGBA, 0) && tjGetErrorCode(t) == TJERR_FATAL) {
                free(to);
                to = NULL;
            } else {
                *w = (uint32_t)iw;
                *h = (uint32_t)ih;
            }
        }
    }
    if (t) tjDestroy(t);
    return to;
}

static uint8_t *decode_webp(const uint8_t *data, size_t len, uint32_t *w, uint32_t *h) {
    WebPDecoderConfig c;
    if (!WebPInitDecoderConfig(&c) || WebPGetFeatures(data, len, &c.input) != VP8_STATUS_OK || c.input.has_animation) return NULL;
    if (!img_dims_ok(c.input.width, c.input.height)) return NULL;
    size_t size = (size_t)c.input.width * (size_t)c.input.height * 4;
    uint8_t *to = malloc(size);
    if (!to) return NULL;
    c.options.use_threads = 1;
    c.output.colorspace = MODE_RGBA;
    c.output.is_external_memory = 1;
    c.output.u.RGBA = (WebPRGBABuffer){to, c.input.width * 4, size};
    if (WebPDecode(data, len, &c) != VP8_STATUS_OK) { free(to); return NULL; }
    *w = (uint32_t)c.input.width;
    *h = (uint32_t)c.input.height;
    return to;
}

static void *work(void *data) {
    Picture *p = data;
    int fd = p->path ? open(p->path, O_RDONLY | O_CLOEXEC) : -1;
    struct stat st;
    if (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 12 && st.st_size < (256 << 20)) {
        uint8_t *file = malloc((size_t)st.st_size);
        size_t n = 0;
        while (file && n < (size_t)st.st_size) {
            ssize_t got = read(fd, file + n, (size_t)st.st_size - n);
            if (got > 0) { n += (size_t)got; continue; }
            if (got < 0 && errno == EINTR) continue;
            break;
        }
        if (file && n > 12) {
            if (!memcmp(file, "\x89PNG", 4)) p->pixels = decode_png(file, n, &p->w, &p->h);
            else if (file[0] == 0xff && file[1] == 0xd8) p->pixels = decode_jpeg(file, n, &p->w, &p->h);
            else if (!memcmp(file, "RIFF", 4) && !memcmp(file + 8, "WEBP", 4)) p->pixels = decode_webp(file, n, &p->w, &p->h);
        }
        free(file);
    }
    if (fd >= 0) close(fd);
    free(p->path);
    p->path = NULL;
    bool sent = false;
    if (done[1] >= 0) {
        for (;;) {
            ssize_t wr = write(done[1], &p, sizeof p);
            if (wr == (ssize_t)sizeof p) { sent = true; break; }
            if (wr < 0 && errno == EINTR) continue;
            break;
        }
    }
    if (!sent) { free(p->pixels); free(p); }
    return NULL;
}

static void ready(int fd, void *data) {
    (void)data;
    Picture *p;
    while (read(fd, &p, sizeof p) == sizeof p) {
        kj_push_owned((KjEvent){.kind = EV_PICTURE, .win = p->win, .a = p->w, .b = p->h, .c = p->tag, .d = p->pixels != NULL}, (char *)p->pixels);
        free(p);
    }
}

void kj_picture_start(void) {
    if (done[0] >= 0) return;
    if (pipe2(done, O_CLOEXEC)) return;
    fcntl(done[0], F_SETFL, O_NONBLOCK);
    kj_watch_fd(done[0], ready, NULL);
}

// Read a picture in a thread. The result comes as EV_PICTURE with this tag.
void kj_picture(const uint8_t *path, size_t len, uint32_t tag) {
    if (done[1] < 0) return;
    Picture *p = calloc(1, sizeof *p);
    if (!p) return;
    p->path = strndup((const char *)path, len);
    if (!p->path) { free(p); return; }
    p->win = kj_current_win_id();
    p->tag = tag;
    pthread_t t;
    if (pthread_create(&t, NULL, work, p)) { free(p->path); free(p); return; }
    pthread_detach(t);
}

static uint8_t *downscale_rgba(const uint8_t *src, uint32_t sw, uint32_t sh, uint32_t dw, uint32_t dh) {
    uint8_t *dst = malloc((size_t)dw * dh * 4);
    if (!dst) return NULL;
    for (uint32_t y = 0; y < dh; y++) {
        uint32_t y0 = (uint32_t)((uint64_t)y * sh / dh);
        uint32_t y1 = (uint32_t)((uint64_t)(y + 1) * sh / dh);
        if (y1 <= y0) y1 = y0 + 1;
        for (uint32_t x = 0; x < dw; x++) {
            uint32_t x0 = (uint32_t)((uint64_t)x * sw / dw);
            uint32_t x1 = (uint32_t)((uint64_t)(x + 1) * sw / dw);
            if (x1 <= x0) x1 = x0 + 1;
            uint32_t sum[4] = {0};
            for (uint32_t sy = y0; sy < y1; sy++) {
                const uint8_t *row = src + (size_t)sy * sw * 4;
                for (uint32_t sx = x0; sx < x1; sx++) {
                    const uint8_t *px = row + (size_t)sx * 4;
                    sum[0] += px[0]; sum[1] += px[1]; sum[2] += px[2]; sum[3] += px[3];
                }
            }
            uint32_t cnt = (y1 - y0) * (x1 - x0);
            uint8_t *d = dst + ((size_t)y * dw + x) * 4;
            d[0] = (uint8_t)(sum[0] / cnt);
            d[1] = (uint8_t)(sum[1] / cnt);
            d[2] = (uint8_t)(sum[2] / cnt);
            d[3] = (uint8_t)(sum[3] / cnt);
        }
    }
    return dst;
}

// Put the picture of the current event into a texture, downscaling if larger than GL_MAX_TEXTURE_SIZE.
void kj_picture_texture(uint32_t texture, uint32_t w, uint32_t h) {
    const uint8_t *src = kj_given();
    if (!src || w == 0 || h == 0) return;
    GLint max_dim = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_dim);
    uint32_t limit = max_dim > 0 ? (uint32_t)max_dim : 4096u;
    uint8_t *scaled = NULL;
    uint32_t tw = w, th = h;
    if (w > limit || h > limit) {
        double s = (double)limit / (double)(w > h ? w : h);
        tw = (uint32_t)(w * s); if (tw < 1) tw = 1; if (tw > limit) tw = limit;
        th = (uint32_t)(h * s); if (th < 1) th = 1; if (th > limit) th = limit;
        scaled = downscale_rgba(src, w, h, tw, th);
        if (!scaled) return;
        src = scaled;
    }
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)tw, (GLsizei)th, 0, GL_RGBA, GL_UNSIGNED_BYTE, src);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_2D);
    free(scaled);
}

static uint8_t *png_pixels;
static size_t png_pixels_size;

// Decode PNG data from a program. Then kj_png_take copies the pixels.
bool kj_png(const uint8_t *data, size_t len, uint32_t *w, uint32_t *h) {
    free(png_pixels);
    png_pixels = NULL;
    png_pixels_size = 0;
    png_pixels = decode_png(data, len, w, h);
    if (png_pixels) png_pixels_size = (size_t)(*w) * (size_t)(*h) * 4;
    return png_pixels != NULL;
}

void kj_png_take(uint8_t *to, size_t room) {
    if (png_pixels && room > 0) {
        size_t n = room < png_pixels_size ? room : png_pixels_size;
        memcpy(to, png_pixels, n);
    }
    free(png_pixels);
    png_pixels = NULL;
    png_pixels_size = 0;
}

// Write pixels to a PNG file. The first row is at the bottom, as OpenGL gives it.
bool kj_save_png(const uint8_t *path, size_t len, uint32_t w, uint32_t h, const uint8_t *pixels) {
    if (!pixels || w == 0 || h == 0 || w > (1u << 28)) return false;
    char *name = strndup((const char *)path, len);
    if (!name) return false;
    png_image p = {.version = PNG_IMAGE_VERSION, .width = w, .height = h, .format = PNG_FORMAT_RGBA, .flags = PNG_IMAGE_FLAG_FAST};
    bool ok = png_image_write_to_file(&p, name, 0, pixels, -(png_int_32)(w * 4), NULL);
    if (!ok) png_image_free(&p);
    free(name);
    return ok;
}
