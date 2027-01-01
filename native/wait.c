// The helpers of `kaiju ctl wait` and `kaiju ctl run`.
#include "shim.h"
#include <regex.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>

// Find the first line of a text that matches an extended regular expression, as `grep -E` does.
// The result is 1 with the place of the line, 0 when no line matches, or -1 when the expression is not valid.
int32_t kj_regex_line(const uint8_t *pattern, size_t pattern_len, const uint8_t *text, size_t text_len, uint32_t *from, uint32_t *to) {
    *from = *to = 0;
    if (pattern_len == 0 || pattern_len > 4096 || memchr(pattern, 0, pattern_len)) return -1;
    char *pat = strndup((const char *)pattern, pattern_len);
    char *txt = malloc(text_len + 1);
    regex_t re;
    if (!pat || !txt || regcomp(&re, pat, REG_EXTENDED | REG_NOSUB) != 0) { free(pat); free(txt); return -1; }
    if (text_len) memcpy(txt, text, text_len);
    txt[text_len] = 0;
    int32_t found = 0;
    for (size_t start = 0; start < text_len;) {
        char *line = txt + start;
        char *end = memchr(line, '\n', text_len - start);
        size_t len = end ? (size_t)(end - line) : text_len - start;
        line[len] = 0;
        if (regexec(&re, line, 0, NULL, 0) == 0) {
            *from = (uint32_t)start;
            *to = (uint32_t)(start + len);
            found = 1;
            break;
        }
        start += len + 1;
    }
    regfree(&re);
    free(pat);
    free(txt);
    return found;
}

// Whether the program in front of a terminal reads single keys, as a shell does at its prompt. A terminal that reads lines gives false.
bool kj_reads_keys(int32_t fd) {
    struct termios t;
    return tcgetattr(fd, &t) == 0 && !(t.c_lflag & ICANON);
}
