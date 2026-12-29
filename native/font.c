// Fonts: fontconfig finds them, HarfBuzz shapes the text and FreeType draws the glyphs.
#include "shim.h"
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MULTIPLE_MASTERS_H
#include FT_OUTLINE_H
#include FT_SYNTHESIS_H
#include FT_TRUETYPE_TABLES_H
#include <hb-ft.h>
#include <hb.h>
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    FT_Face face;
    hb_font_t *hb;
    char *path;
    int index;
    bool color, fake_bold, fake_italic;
    // A bitmap font has fixed sizes, so its glyphs get this scale.
    float scale;
} Font;

typedef struct {
    float width, ascent, descent, height, underline, thickness, strike;
} KjMetrics;

typedef struct {
    int32_t left, top;
    uint32_t w, h, color;
} KjGlyph;

static FT_Library ft;
static Font *fonts[256];
static uint32_t font_count;
static uint32_t base[4];
static bool base_loaded[4];
static FcFontSet *fallbacks[4];
static float px;
static char *family;
static hb_buffer_t *shape_buffer;

static pthread_t preload_tid;
static bool preload_active;
static char *preload_family;
static float preload_px;
static bool preload_ok;

static void close_font(Font *f) {
    if (f->hb) hb_font_destroy(f->hb);
    if (f->face) FT_Done_Face(f->face);
    free(f->path);
    free(f);
}

static int open_font(FcPattern *match, bool bold, bool italic) {
    FcChar8 *path;
    int index = 0, weight = FC_WEIGHT_REGULAR, slant = FC_SLANT_ROMAN;
    if (FcPatternGetString(match, FC_FILE, 0, &path) != FcResultMatch) return -1;
    FcPatternGetInteger(match, FC_INDEX, 0, &index);
    FcPatternGetInteger(match, FC_WEIGHT, 0, &weight);
    FcPatternGetInteger(match, FC_SLANT, 0, &slant);
    bool fake_bold = bold && weight < FC_WEIGHT_DEMIBOLD, fake_italic = italic && slant == FC_SLANT_ROMAN;
    for (uint32_t i = 0; i < font_count; i++)
        if (fonts[i]->index == index && fonts[i]->fake_bold == fake_bold && fonts[i]->fake_italic == fake_italic && !strcmp(fonts[i]->path, (char *)path)) return i;
    if (font_count == 256) return -1;
    Font *f = calloc(1, sizeof *f);
    if (FT_New_Face(ft, (char *)path, index & 0xffff, &f->face)) { free(f); return -1; }
    if (index >> 16) FT_Set_Named_Instance(f->face, index >> 16);
    f->path = strdup((char *)path);
    f->index = index;
    f->scale = 1;
    f->color = FT_HAS_COLOR(f->face);
    f->fake_bold = fake_bold;
    f->fake_italic = fake_italic;
    if (FT_IS_SCALABLE(f->face)) FT_Set_Char_Size(f->face, 0, (FT_F26Dot6)lroundf(px * 64), 72, 72);
    else if (f->face->num_fixed_sizes > 0) {
        int best = 0;
        for (int i = 1; i < f->face->num_fixed_sizes; i++) {
            float now = f->face->available_sizes[best].y_ppem / 64.f, next = f->face->available_sizes[i].y_ppem / 64.f;
            if (now < px ? next > now : next >= px && next < now) best = i;
        }
        FT_Select_Size(f->face, best);
        f->scale = px / (f->face->available_sizes[best].y_ppem / 64.f);
    }
    f->hb = hb_ft_font_create_referenced(f->face);
    hb_ft_font_set_load_flags(f->hb, FT_LOAD_DEFAULT | FT_LOAD_NO_HINTING);
    fonts[font_count] = f;
    return font_count++;
}

static FcPattern *pattern(uint32_t style) {
    FcPattern *p = FcNameParse((const FcChar8 *)family);
    if (!p) p = FcPatternCreate();
    if (style & 1) { FcPatternDel(p, FC_WEIGHT); FcPatternAddInteger(p, FC_WEIGHT, FC_WEIGHT_BOLD); }
    if (style & 2) { FcPatternDel(p, FC_SLANT); FcPatternAddInteger(p, FC_SLANT, FC_SLANT_ITALIC); }
    FcPatternAddDouble(p, FC_PIXEL_SIZE, px);
    FcConfigSubstitute(NULL, p, FcMatchPattern);
    FcDefaultSubstitute(p);
    return p;
}

static float advance(FT_Face f, uint32_t cp) {
    if (FT_Load_Char(f, cp, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)) return 0;
    return f->glyph->linearHoriAdvance / 65536.f;
}

static uint32_t ensure_base(uint32_t style) {
    uint32_t s = style & 3;
    if (base_loaded[s]) return base[s];
    FcPattern *p = pattern(s);
    FcResult r;
    FcPattern *match = FcFontMatch(NULL, p, &r);
    int f = match ? open_font(match, s & 1, s & 2) : -1;
    if (match) FcPatternDestroy(match);
    FcPatternDestroy(p);
    base[s] = f < 0 ? base[0] : (uint32_t)f;
    base_loaded[s] = true;
    return base[s];
}

static void *preload_worker(void *arg) {
    (void)arg;
    if (!ft && FT_Init_FreeType(&ft)) return NULL;
    family = strdup(preload_family);
    px = preload_px;
    FcPattern *p = pattern(0);
    FcResult r;
    FcPattern *match = FcFontMatch(NULL, p, &r);
    int f0 = match ? open_font(match, false, false) : -1;
    if (match) FcPatternDestroy(match);
    FcPatternDestroy(p);
    if (f0 >= 0) {
        base[0] = (uint32_t)f0;
        base_loaded[0] = true;
        preload_ok = true;
    }
    return NULL;
}

// Start matching and opening the regular font on a background thread while EGL/Wayland initializes.
void kj_fonts_preload(const uint8_t *name, size_t len, float size) {
    if (preload_active || font_count > 0) return;
    free(preload_family);
    preload_family = strndup((const char *)name, len);
    preload_px = size;
    preload_ok = false;
    if (!pthread_create(&preload_tid, NULL, preload_worker, NULL)) preload_active = true;
}

static void resize_font_face(Font *f, float size) {
    f->scale = 1;
    if (FT_IS_SCALABLE(f->face)) FT_Set_Char_Size(f->face, 0, (FT_F26Dot6)lroundf(size * 64), 72, 72);
    else if (f->face->num_fixed_sizes > 0) {
        int best = 0;
        for (int i = 1; i < f->face->num_fixed_sizes; i++) {
            float now = f->face->available_sizes[best].y_ppem / 64.f, next = f->face->available_sizes[i].y_ppem / 64.f;
            if (now < size ? next > now : next >= size && next < now) best = i;
        }
        FT_Select_Size(f->face, best);
        f->scale = size / (f->face->available_sizes[best].y_ppem / 64.f);
    }
    hb_ft_font_changed(f->hb);
}

// Load the regular style of a font; bold/italic styles load lazily on first use.
bool kj_fonts(const uint8_t *name, size_t len, float size, bool fresh, KjMetrics *m) {
    if (preload_active) {
        pthread_join(preload_tid, NULL);
        preload_active = false;
    }
    if (!fresh && preload_ok && font_count == 1 && base_loaded[0] && preload_family && strlen(preload_family) == len && !memcmp(preload_family, name, len)) {
        preload_ok = false;
        if (fabsf(size - px) > 0.01f) {
            px = size;
            resize_font_face(fonts[base[0]], size);
        }
    } else {
        preload_ok = false;
        if (!ft && FT_Init_FreeType(&ft)) return false;
        if (fresh) FcInitReinitialize();
        for (uint32_t i = 0; i < font_count; i++) close_font(fonts[i]);
        font_count = 0;
        for (int i = 0; i < 4; i++) {
            if (fallbacks[i]) FcFontSetDestroy(fallbacks[i]);
            fallbacks[i] = NULL;
            base_loaded[i] = false;
            base[i] = 0;
        }
        free(family);
        family = strndup((const char *)name, len);
        px = size;
        FcPattern *p = pattern(0);
        FcResult r;
        FcPattern *match = FcFontMatch(NULL, p, &r);
        int f0 = match ? open_font(match, false, false) : -1;
        if (match) FcPatternDestroy(match);
        FcPatternDestroy(p);
        if (f0 < 0) return false;
        base[0] = (uint32_t)f0;
        base_loaded[0] = true;
    }
    FT_Face f = fonts[base[0]]->face;
    float k = fonts[base[0]]->scale, em = px / f->units_per_EM;
    if (FT_IS_SCALABLE(f)) {
        TT_OS2 *os2 = FT_Get_Sfnt_Table(f, FT_SFNT_OS2);
        float gap = 0;
        m->ascent = f->ascender * em; m->descent = -f->descender * em;
        TT_HoriHeader *hhea = FT_Get_Sfnt_Table(f, FT_SFNT_HHEA);
        if (hhea && (hhea->Ascender || hhea->Descender)) { m->ascent = hhea->Ascender * em; m->descent = -hhea->Descender * em; gap = hhea->Line_Gap * em; }
        if (os2 && (os2->fsSelection & 128)) { m->ascent = os2->sTypoAscender * em; m->descent = -os2->sTypoDescender * em; gap = os2->sTypoLineGap * em; }
        m->height = m->ascent + m->descent + gap;
        m->ascent += gap / 2;
        m->underline = -f->underline_position * em;
        m->thickness = f->underline_thickness * em;
        m->strike = os2 && os2->yStrikeoutPosition ? os2->yStrikeoutPosition * em : m->ascent * 0.3f;
        m->width = advance(f, 'M');
        if (m->width <= 0) m->width = f->max_advance_width * em;
    } else {
        FT_Size_Metrics *s = &f->size->metrics;
        m->ascent = s->ascender / 64.f * k; m->descent = -s->descender / 64.f * k; m->height = s->height / 64.f * k;
        m->width = s->max_advance / 64.f * k; m->underline = 1; m->thickness = 1; m->strike = m->ascent * 0.3f;
    }
    return m->width > 0 && m->height > 0;
}

// Find a font for a code point. The result has the font in the high 32 bits and the glyph in the low 32 bits. 0 is no glyph.
uint64_t kj_find(uint32_t style, uint32_t cp, bool want_color) {
    uint32_t b = ensure_base(style);
    uint32_t g = FT_Get_Char_Index(fonts[b]->face, cp);
    if (g && !want_color) return ((uint64_t)b << 32) | g;
    FcFontSet **set = &fallbacks[style & 3];
    if (!*set) {
        FcPattern *p = pattern(style);
        FcResult r;
        *set = FcFontSort(NULL, p, FcTrue, NULL, &r);
        FcPatternDestroy(p);
        if (!*set) return ((uint64_t)b << 32) | g;
    }
    for (int pass = want_color ? 0 : 1; pass < 2; pass++) {
        for (int i = 0; i < (*set)->nfont; i++) {
            FcPattern *p = (*set)->fonts[i];
            FcCharSet *chars;
            if (FcPatternGetCharSet(p, FC_CHARSET, 0, &chars) != FcResultMatch || !FcCharSetHasChar(chars, cp)) continue;
            FcBool color = FcFalse;
            FcPatternGetBool(p, FC_COLOR, 0, &color);
            if (pass == 0 && !color) continue;
            int f = open_font(p, style & 1, style & 2);
            if (f < 0) continue;
            uint32_t found = FT_Get_Char_Index(fonts[f]->face, cp);
            if (found) return ((uint64_t)(uint32_t)f << 32) | found;
        }
    }
    return g ? ((uint64_t)b << 32) | g : 0;
}

// Shape text with one font. Write the glyph and the x offset in pixels of each result, and return their number.
uint32_t kj_shape(uint32_t font, const uint32_t *text, size_t len, uint32_t *glyphs, size_t room, uint32_t *clusters, size_t room2, float *xs, size_t room3) {
    if (!shape_buffer) shape_buffer = hb_buffer_create();
    hb_buffer_clear_contents(shape_buffer);
    hb_buffer_add_utf32(shape_buffer, text, len, 0, len);
    hb_buffer_guess_segment_properties(shape_buffer);
    hb_shape(fonts[font]->hb, shape_buffer, NULL, 0);
    unsigned n;
    hb_glyph_info_t *info = hb_buffer_get_glyph_infos(shape_buffer, &n);
    hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(shape_buffer, &n);
    if (n > room) n = room;
    float x = 0;
    for (unsigned i = 0; i < n; i++) {
        glyphs[i] = info[i].codepoint;
        clusters[i] = info[i].cluster;
        xs[i] = x + pos[i].x_offset / 64.f;
        x += pos[i].x_advance / 64.f;
    }
    return n;
}

static uint8_t *drawn;
static size_t drawn_cap;

static uint8_t *room_for(size_t n) {
    if (n > drawn_cap) { drawn_cap = n * 2; drawn = realloc(drawn, drawn_cap); }
    return drawn;
}

// Draw a glyph. `fit_w` and `fit_h` are the largest size, or 0. Then kj_glyph_take copies the pixels.
bool kj_glyph(uint32_t font, uint32_t glyph, float shift, float fit_w, float fit_h, KjGlyph *out) {
    Font *f = fonts[font];
    FT_Face face = f->face;
    if (FT_Load_Glyph(face, glyph, FT_LOAD_NO_HINTING | (f->color ? FT_LOAD_COLOR : FT_LOAD_NO_BITMAP)) && FT_Load_Glyph(face, glyph, FT_LOAD_NO_HINTING)) return false;
    FT_GlyphSlot slot = face->glyph;
    float k = f->scale;
    if (slot->format == FT_GLYPH_FORMAT_OUTLINE) {
        if (f->fake_bold) FT_Outline_Embolden(&slot->outline, (FT_Pos)(px * 64 / 28));
        if (f->fake_italic) FT_GlyphSlot_Oblique(slot);
        FT_BBox box;
        FT_Outline_Get_CBox(&slot->outline, &box);
        float w = (box.xMax - box.xMin) / 64.f, h = (box.yMax - box.yMin) / 64.f, fit = 1;
        if (fit_w > 0 && w > fit_w) fit = fit_w / w;
        if (fit_h > 0 && h * fit > fit_h) fit = fit_h / h;
        if (fit < 1) {
            FT_Matrix m = {(FT_Fixed)(fit * 65536), 0, 0, (FT_Fixed)(fit * 65536)};
            FT_Outline_Transform(&slot->outline, &m);
        }
        if (shift != 0) FT_Outline_Translate(&slot->outline, (FT_Pos)(shift * 64), 0);
        if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL)) return false;
        k = 1;
    } else if (slot->format != FT_GLYPH_FORMAT_BITMAP && FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL)) return false;
    FT_Bitmap *b = &slot->bitmap;
    uint32_t w = b->width, h = b->rows;
    *out = (KjGlyph){.left = slot->bitmap_left, .top = slot->bitmap_top, .w = w, .h = h, .color = b->pixel_mode == FT_PIXEL_MODE_BGRA};
    if (!w || !h) return true;
    if (out->color) {
        if (fit_w > 0 && w * k > fit_w) k = fit_w / w;
        if (fit_h > 0 && h * k > fit_h) k = fit_h / h;
        uint32_t tw = fmaxf(1, roundf(w * k)), th = fmaxf(1, roundf(h * k));
        uint8_t *to = room_for((size_t)tw * th * 4);
        // Each new pixel is the mean of the old pixels that it covers.
        for (uint32_t y = 0; y < th; y++) {
            uint32_t y0 = (uint64_t)y * h / th, y1 = (uint64_t)(y + 1) * h / th;
            if (y1 <= y0) y1 = y0 + 1;
            for (uint32_t x = 0; x < tw; x++) {
                uint32_t x0 = (uint64_t)x * w / tw, x1 = (uint64_t)(x + 1) * w / tw, sum[4] = {0};
                if (x1 <= x0) x1 = x0 + 1;
                for (uint32_t v = y0; v < y1; v++) for (uint32_t u = x0; u < x1; u++) for (int c = 0; c < 4; c++) sum[c] += b->buffer[v * b->pitch + u * 4 + c];
                uint32_t n = (y1 - y0) * (x1 - x0);
                uint8_t *p = to + ((size_t)y * tw + x) * 4;
                p[0] = sum[2] / n; p[1] = sum[1] / n; p[2] = sum[0] / n; p[3] = sum[3] / n;
            }
        }
        out->w = tw; out->h = th;
        out->left = roundf(out->left * k); out->top = roundf(out->top * k);
        return true;
    }
    uint8_t *to = room_for((size_t)w * h);
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t *from = b->buffer + (ptrdiff_t)y * b->pitch;
        if (b->pixel_mode == FT_PIXEL_MODE_MONO) for (uint32_t x = 0; x < w; x++) to[y * w + x] = from[x / 8] & (128 >> x % 8) ? 255 : 0;
        else memcpy(to + (size_t)y * w, from, w);
    }
    return true;
}

void kj_glyph_take(uint8_t *to, size_t room) { memcpy(to, drawn, room); }
bool kj_font_own(uint32_t font) {
    for (int i = 0; i < 4; i++) if (base_loaded[i] && base[i] == font) return true;
    return false;
}
bool kj_font_color(uint32_t font) { return fonts[font]->color; }
// The advance of a glyph in pixels.
float kj_advance(uint32_t font, uint32_t glyph) {
    if (FT_Load_Glyph(fonts[font]->face, glyph, FT_LOAD_NO_HINTING | (fonts[font]->color ? FT_LOAD_COLOR : 0))) return 0;
    return fonts[font]->face->glyph->advance.x / 64.f * fonts[font]->scale;
}
