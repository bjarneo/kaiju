// Pictures: the background of the window, PNG data from programs, and screenshots.
#define GL_GLEXT_PROTOTYPES
#include "shim.h"
#include <GL/gl.h>
#include <GL/glext.h>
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

typedef struct { char *path; uint32_t win, tag, w, h; uint8_t *pixels; } Picture;
static int done[2] = {-1, -1};

static uint8_t *decode_png(const uint8_t *data, size_t len, uint32_t *w, uint32_t *h) {
    png_image p = {.version = PNG_IMAGE_VERSION};
    if (!png_image_begin_read_from_memory(&p, data, len)) return NULL;
    p.format = PNG_FORMAT_RGBA;
    if (p.width > 16384 || p.height > 16384) { png_image_free(&p); return NULL; }
    uint8_t *to = malloc(PNG_IMAGE_SIZE(p));
    if (!to || !png_image_finish_read(&p, NULL, to, 0, NULL)) { free(to); png_image_free(&p); return NULL; }
    *w = p.width; *h = p.height;
    return to;
}

static uint8_t *decode_jpeg(const uint8_t *data, size_t len, uint32_t *w, uint32_t *h) {
    tjhandle t = tjInitDecompress();
    int iw, ih, sub, space;
    uint8_t *to = NULL;
    if (t && !tjDecompressHeader3(t, data, len, &iw, &ih, &sub, &space) && iw <= 16384 && ih <= 16384 && (to = malloc((size_t)iw * ih * 4))) {
        // A warning still gives a picture, so only an empty result is an error.
        if (tjDecompress2(t, data, len, to, iw, 0, ih, TJPF_RGBA, 0) && tjGetErrorCode(t) == TJERR_FATAL) { free(to); to = NULL; }
        *w = iw; *h = ih;
    }
    if (t) tjDestroy(t);
    return to;
}

static uint8_t *decode_webp(const uint8_t *data, size_t len, uint32_t *w, uint32_t *h) {
    WebPDecoderConfig c;
    if (!WebPInitDecoderConfig(&c) || WebPGetFeatures(data, len, &c.input) != VP8_STATUS_OK || c.input.has_animation) return NULL;
    size_t size = (size_t)c.input.width * c.input.height * 4;
    uint8_t *to = malloc(size);
    c.options.use_threads = 1;
    c.output.colorspace = MODE_RGBA;
    c.output.is_external_memory = 1;
    c.output.u.RGBA = (WebPRGBABuffer){to, c.input.width * 4, size};
    if (!to || WebPDecode(data, len, &c) != VP8_STATUS_OK) { free(to); return NULL; }
    *w = c.input.width; *h = c.input.height;
    return to;
}

static void *work(void *data) {
    Picture *p = data;
    int fd = open(p->path, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 12 && st.st_size < 256 << 20) {
        uint8_t *file = malloc(st.st_size);
        size_t n = 0;
        ssize_t got;
        while (file && n < (size_t)st.st_size && (got = read(fd, file + n, st.st_size - n)) > 0) n += got;
        if (file && n > 12) {
            if (!memcmp(file, "\x89PNG", 4)) p->pixels = decode_png(file, n, &p->w, &p->h);
            else if (file[0] == 0xff && file[1] == 0xd8) p->pixels = decode_jpeg(file, n, &p->w, &p->h);
            else if (!memcmp(file, "RIFF", 4) && !memcmp(file + 8, "WEBP", 4)) p->pixels = decode_webp(file, n, &p->w, &p->h);
        }
        free(file);
    }
    if (fd >= 0) close(fd);
    free(p->path);
    if (write(done[1], &p, sizeof p) != sizeof p) {}
    return NULL;
}

static void ready(int fd, void *data) {
    Picture *p;
    while (read(fd, &p, sizeof p) == sizeof p) {
        kj_push_owned((KjEvent){.kind = EV_PICTURE, .win = p->win, .a = p->w, .b = p->h, .c = p->tag, .d = p->pixels != NULL}, (char *)p->pixels);
        free(p);
    }
}

void kj_picture_start(void) {
    if (pipe2(done, O_CLOEXEC)) return;
    fcntl(done[0], F_SETFL, O_NONBLOCK);
    kj_watch_fd(done[0], ready, NULL);
}

// Read a picture in a thread. The result comes as EV_PICTURE with this tag.
void kj_picture(const uint8_t *path, size_t len, uint32_t tag) {
    Picture *p = calloc(1, sizeof *p);
    p->path = strndup((const char *)path, len);
    p->win = kj_current_win_id();
    p->tag = tag;
    pthread_t t;
    if (pthread_create(&t, NULL, work, p)) { free(p->path); free(p); return; }
    pthread_detach(t);
}

// Put the picture of the current event into a texture.
void kj_picture_texture(uint32_t texture, uint32_t w, uint32_t h) {
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, kj_given());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_2D);
}

static uint8_t *png_pixels;

// Decode PNG data from a program. Then kj_png_take copies the pixels.
bool kj_png(const uint8_t *data, size_t len, uint32_t *w, uint32_t *h) {
    free(png_pixels);
    png_pixels = decode_png(data, len, w, h);
    return png_pixels != NULL;
}
void kj_png_take(uint8_t *to, size_t room) {
    if (png_pixels) memcpy(to, png_pixels, room);
    free(png_pixels);
    png_pixels = NULL;
}

// Write pixels to a PNG file. The first row is at the bottom, as OpenGL gives it.
bool kj_save_png(const uint8_t *path, size_t len, uint32_t w, uint32_t h, const uint8_t *pixels) {
    char *name = strndup((const char *)path, len);
    png_image p = {.version = PNG_IMAGE_VERSION, .width = w, .height = h, .format = PNG_FORMAT_RGBA, .flags = PNG_IMAGE_FLAG_FAST};
    bool ok = png_image_write_to_file(&p, name, 0, pixels, -(png_int_32)(w * 4), NULL);
    free(name);
    return ok;
}
