// The OpenGL calls that need a pointer to a pointer or a name.
#define GL_GLEXT_PROTOTYPES
#include "shim.h"
#include <GL/gl.h>
#include <GL/glext.h>
#include <stdio.h>
#include <string.h>

static GLuint compile(GLenum kind, const uint8_t *text, size_t len, char *log, size_t room) {
    GLuint s = glCreateShader(kind);
    const char *src = (const char *)text;
    GLint n = len, ok;
    glShaderSource(s, 1, &src, &n);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (ok) return s;
    glGetShaderInfoLog(s, room, NULL, log);
    glDeleteShader(s);
    return 0;
}

// Make a program. Return 0 after an error, and write the message into `log`.
uint32_t kj_program(const uint8_t *vertex, size_t vn, const uint8_t *pixel, size_t pn, uint8_t *log, size_t room) {
    memset(log, 0, room);
    GLuint v = compile(GL_VERTEX_SHADER, vertex, vn, (char *)log, room), f = v ? compile(GL_FRAGMENT_SHADER, pixel, pn, (char *)log, room) : 0;
    if (!v || !f) { if (v) glDeleteShader(v); return 0; }
    GLuint p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v); glDeleteShader(f);
    GLint ok;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (ok) return p;
    glGetProgramInfoLog(p, room, NULL, (char *)log);
    glDeleteProgram(p);
    return 0;
}

int32_t kj_uniform(uint32_t program, const uint8_t *name, size_t len) {
    char s[64];
    snprintf(s, sizeof s, "%.*s", (int)len, name);
    return glGetUniformLocation(program, s);
}

int32_t kj_gl_version(void) {
    GLint a = 0, b = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &a); glGetIntegerv(GL_MINOR_VERSION, &b);
    return a * 10 + b;
}

void kj_delete_textures(int32_t n, uint32_t t) { glDeleteTextures(1, &t); }
