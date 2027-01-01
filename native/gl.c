// The OpenGL calls that need a pointer to a pointer or a name.
#define GL_GLEXT_PROTOTYPES
#include "shim.h"
#include <GL/gl.h>
#include <GL/glext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROG_CACHE_MAX 128

typedef struct {
    uint64_t vh, ph;
    size_t vlen, plen;
    uint8_t *vsrc, *psrc;
    GLuint prog;
} ProgCache;

static ProgCache prog_cache[PROG_CACHE_MAX];
static size_t prog_cache_len;

static uint64_t fnv1a(const uint8_t *d, size_t n) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < n; i++) { h ^= d[i]; h *= 1099511628211ULL; }
    return h;
}

void kj_gl_clear_cache(void) {
    for (size_t i = 0; i < prog_cache_len; i++) {
        free(prog_cache[i].vsrc);
        free(prog_cache[i].psrc);
    }
    prog_cache_len = 0;
}

static GLuint compile(GLenum kind, const uint8_t *text, size_t len, char *log, size_t room) {
    GLuint s = glCreateShader(kind);
    if (!s) return 0;
    const char *src = (const char *)text;
    GLint n = (GLint)len, ok = 0;
    glShaderSource(s, 1, &src, &n);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (ok) return s;
    if (room > 0) glGetShaderInfoLog(s, (GLsizei)room, NULL, log);
    glDeleteShader(s);
    return 0;
}

// Make a program (process-cached across shader switches and multi-window server sessions).
// Return 0 after an error, and write the message into `log`.
uint32_t kj_program(const uint8_t *vertex, size_t vn, const uint8_t *pixel, size_t pn, uint8_t *log, size_t room) {
    if (log && room > 0) memset(log, 0, room);
    uint64_t vh = fnv1a(vertex, vn), ph = fnv1a(pixel, pn);
    for (size_t i = 0; i < prog_cache_len; i++) {
        ProgCache *e = &prog_cache[i];
        if (e->vh == vh && e->ph == ph && e->vlen == vn && e->plen == pn &&
            !memcmp(e->vsrc, vertex, vn) && !memcmp(e->psrc, pixel, pn) && glIsProgram(e->prog)) {
            return e->prog;
        }
    }
    GLuint v = compile(GL_VERTEX_SHADER, vertex, vn, (char *)log, room), f = v ? compile(GL_FRAGMENT_SHADER, pixel, pn, (char *)log, room) : 0;
    if (!v || !f) { if (v) glDeleteShader(v); return 0; }
    GLuint p = glCreateProgram();
    if (!p) { glDeleteShader(v); glDeleteShader(f); return 0; }
    glAttachShader(p, v); glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v); glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (ok) {
        if (prog_cache_len < PROG_CACHE_MAX) {
            uint8_t *vc = malloc(vn ? vn : 1), *pc = malloc(pn ? pn : 1);
            if (vc && pc) {
                if (vn) memcpy(vc, vertex, vn);
                if (pn) memcpy(pc, pixel, pn);
                prog_cache[prog_cache_len++] = (ProgCache){vh, ph, vn, pn, vc, pc, p};
            } else { free(vc); free(pc); }
        }
        return p;
    }
    if (log && room > 0) glGetProgramInfoLog(p, (GLsizei)room, NULL, (char *)log);
    glDeleteProgram(p);
    return 0;
}

int32_t kj_uniform(uint32_t program, const uint8_t *name, size_t len) {
    char stack_s[128];
    char *s = len < sizeof stack_s ? stack_s : malloc(len + 1);
    if (!s) return -1;
    memcpy(s, name, len);
    s[len] = 0;
    int32_t loc = glGetUniformLocation(program, s);
    if (s != stack_s) free(s);
    return loc;
}

int32_t kj_gl_version(void) {
    GLint a = 0, b = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &a); glGetIntegerv(GL_MINOR_VERSION, &b);
    return a * 10 + b;
}

int32_t kj_max_texture_size(void) {
    GLint s = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &s);
    return s > 0 ? s : 2048;
}

bool kj_frame_complete(void) {
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

void kj_delete_textures(int32_t n, uint32_t t) { if (n > 0 && t) glDeleteTextures(1, &t); }
void kj_delete_frames(int32_t n, uint32_t f) { if (n > 0 && f) glDeleteFramebuffers(1, &f); }
void kj_delete_arrays(int32_t n, uint32_t v) { if (n > 0 && v) glDeleteVertexArrays(1, &v); }
void kj_delete_buffers(int32_t n, uint32_t b) { if (n > 0 && b) glDeleteBuffers(1, &b); }
