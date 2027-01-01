// Fonts: fontconfig finds them, HarfBuzz shapes the text and FreeType draws the glyphs.
// Supports comma-separated fallback lists, separate bold/italic/bold-italic specs,
// OpenType fontfeatures, configurable bitmap/emoji scaling filters, and monospace heuristics.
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

#define MAX_EXPLICIT_FONTS 16
#define MAX_HB_FEATURES 32

typedef struct {
    FT_Face face;
    hb_font_t *hb;
    char *path;
    int index;
    bool color, fake_bold, fake_italic;
    // A bitmap font has fixed sizes, so its glyphs get this scale.
    float scale;
    float target_px;
    hb_feature_t features[MAX_HB_FEATURES];
    unsigned feature_count;
} Font;

typedef struct {
    float width, ascent, descent, height, underline, thickness, strike;
    uint32_t not_monospace;
} KjMetrics;

typedef struct {
    int32_t left, top;
    uint32_t w, h, color;
} KjGlyph;

static FT_Library ft;
static Font *fonts[256];
static uint32_t font_count;

// Per-style (0=regular, 1=bold, 2=italic, 3=bold-italic) explicit primary + fallback fonts.
static uint32_t style_fonts[4][MAX_EXPLICIT_FONTS];
static uint32_t style_font_count[4];
static bool style_loaded[4];
static char *style_specs[4];
static FcFontSet *fallbacks[4];
static FcFontSet *color_fallbacks;

static float px;
static float current_dpi = 96.0f;
static uint32_t current_scale_filter = 4; // 0=box, 1=nearest, 2=bicubic, 3=lanczos2, 4=lanczos3
static bool current_ligatures = true;
static hb_feature_t global_features[MAX_HB_FEATURES];
static unsigned global_feature_count;
static hb_buffer_t *shape_buffer;

static pthread_t preload_tid;
static bool preload_active;
static char *preload_family;
static float preload_px;
static bool preload_ok;
static bool font_opts_dirty = true;
static char *cached_features;
static bool cached_metrics_valid;
static KjMetrics cached_metrics;

static void close_font(Font *f) {
    if (f->hb) hb_font_destroy(f->hb);
    if (f->face) FT_Done_Face(f->face);
    free(f->path);
    free(f);
}

static void parse_features_str(const char *s, hb_feature_t *out, unsigned *count) {
    if (!s || !*s) return;
    const char *p = s;
    while (*p && *count < MAX_HB_FEATURES) {
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        if (!*p) break;
        const char *end = p;
        while (*end && *end != ',' && *end != ' ' && *end != '\t') end++;
        hb_feature_t feat;
        if (hb_feature_from_string(p, (int)(end - p), &feat)) out[(*count)++] = feat;
        p = end;
    }
}

static int open_font(FcPattern *match, bool bold, bool italic, float target_px, const hb_feature_t *extra_feats, unsigned extra_count) {
    FcChar8 *path;
    int index = 0, weight = FC_WEIGHT_REGULAR, slant = FC_SLANT_ROMAN;
    if (FcPatternGetString(match, FC_FILE, 0, &path) != FcResultMatch) return -1;
    FcPatternGetInteger(match, FC_INDEX, 0, &index);
    FcPatternGetInteger(match, FC_WEIGHT, 0, &weight);
    FcPatternGetInteger(match, FC_SLANT, 0, &slant);
    bool fake_bold = bold && weight < FC_WEIGHT_DEMIBOLD, fake_italic = italic && slant == FC_SLANT_ROMAN;
    // Extract Fontconfig fontfeatures from matched pattern as well.
    hb_feature_t feats[MAX_HB_FEATURES];
    unsigned fcount = 0;
    for (unsigned i = 0; i < extra_count && fcount < MAX_HB_FEATURES; i++) feats[fcount++] = extra_feats[i];
    for (int fi = 0;; fi++) {
        FcChar8 *fstr = NULL;
        if (FcPatternGetString(match, FC_FONT_FEATURES, fi, &fstr) != FcResultMatch) break;
        parse_features_str((const char *)fstr, feats, &fcount);
    }
    for (uint32_t i = 0; i < font_count; i++) {
        if (fonts[i]->index == index && fonts[i]->fake_bold == fake_bold && fonts[i]->fake_italic == fake_italic &&
            fabsf(fonts[i]->target_px - target_px) < 0.01f &&
            fonts[i]->feature_count == fcount && !strcmp(fonts[i]->path, (char *)path) &&
            (fcount == 0 || !memcmp(fonts[i]->features, feats, fcount * sizeof(hb_feature_t)))) {
            return (int)i;
        }
    }
    if (font_count == 256) return -1;
    Font *f = calloc(1, sizeof *f);
    if (!f) return -1;
    if (FT_New_Face(ft, (char *)path, index & 0xffff, &f->face)) { free(f); return -1; }
    if (index >> 16) FT_Set_Named_Instance(f->face, index >> 16);
    f->path = strdup((char *)path);
    if (!f->path) { FT_Done_Face(f->face); free(f); return -1; }
    f->index = index;
    f->scale = 1;
    f->target_px = target_px;
    f->color = FT_HAS_COLOR(f->face);
    f->fake_bold = fake_bold;
    f->fake_italic = fake_italic;
    f->feature_count = fcount;
    if (fcount) memcpy(f->features, feats, fcount * sizeof(hb_feature_t));
    if (FT_IS_SCALABLE(f->face)) FT_Set_Char_Size(f->face, 0, (FT_F26Dot6)lroundf(target_px * 64), 72, 72);
    else if (f->face->num_fixed_sizes > 0) {
        int best = 0;
        for (int i = 1; i < f->face->num_fixed_sizes; i++) {
            float now = f->face->available_sizes[best].y_ppem / 64.f, next = f->face->available_sizes[i].y_ppem / 64.f;
            if (now < target_px ? next > now : next >= target_px && next < now) best = i;
        }
        FT_Select_Size(f->face, best);
        float ppem = f->face->available_sizes[best].y_ppem / 64.f;
        f->scale = ppem > 0.0f ? (target_px / ppem) : 1.0f;
    }
    f->hb = hb_ft_font_create_referenced(f->face);
    hb_ft_font_set_load_flags(f->hb, FT_LOAD_DEFAULT | FT_LOAD_NO_HINTING);
    fonts[font_count] = f;
    return (int)font_count++;
}

static FcPattern *pattern_from_spec(const char *spec, uint32_t style, bool force_style, float *out_px, hb_feature_t *out_feats, unsigned *out_fcount) {
    *out_px = px;
    *out_fcount = 0;
    FcPattern *p = FcNameParse((const FcChar8 *)spec);
    if (!p) p = FcPatternCreate();
    // Extract explicit :fontfeatures= before Fontconfig substitution.
    for (int i = 0;; i++) {
        FcChar8 *fs = NULL;
        if (FcPatternGetString(p, FC_FONT_FEATURES, i, &fs) != FcResultMatch) break;
        parse_features_str((const char *)fs, out_feats, out_fcount);
    }
    double val = 0;
    if (FcPatternGetDouble(p, FC_PIXEL_SIZE, 0, &val) == FcResultMatch && val > 0) {
        *out_px = (float)val;
    } else if (FcPatternGetDouble(p, FC_SIZE, 0, &val) == FcResultMatch && val > 0) {
        *out_px = (float)(val * current_dpi / 72.0);
        FcPatternAddDouble(p, FC_PIXEL_SIZE, *out_px);
    } else {
        FcPatternAddDouble(p, FC_PIXEL_SIZE, px);
    }
    if (force_style) {
        if (style & 1) { FcPatternDel(p, FC_WEIGHT); FcPatternAddInteger(p, FC_WEIGHT, FC_WEIGHT_BOLD); }
        if (style & 2) { FcPatternDel(p, FC_SLANT); FcPatternAddInteger(p, FC_SLANT, FC_SLANT_ITALIC); }
    }
    FcConfigSubstitute(NULL, p, FcMatchPattern);
    FcDefaultSubstitute(p);
    return p;
}

static float advance(FT_Face f, uint32_t cp) {
    if (FT_Load_Char(f, cp, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)) return 0;
    return f->glyph->linearHoriAdvance / 65536.f;
}

// Load comma-separated fonts for `style` (0..3).
static uint32_t ensure_style(uint32_t style) {
    uint32_t s = style & 3;
    if (style_loaded[s]) return style_font_count[s] > 0 ? style_fonts[s][0] : style_fonts[0][0];
    style_loaded[s] = true;
    style_font_count[s] = 0;
    bool custom = s != 0 && style_specs[s] && style_specs[s][0];
    const char *list = custom ? style_specs[s] : (style_specs[0] ? style_specs[0] : "monospace");
    const char *p = list;
    while (*p && style_font_count[s] < MAX_EXPLICIT_FONTS) {
        while (*p == ' ' || *p == '\t' || *p == ',') p++;
        if (!*p) break;
        const char *end = p;
        bool in_feats = false;
        while (*end) {
            if (*end == ':') in_feats = (strncmp(end + 1, "fontfeatures=", 13) == 0);
            if (*end == ',') {
                if (in_feats && end[1] && end[1] != ' ' && end[1] != '\t') { end++; continue; }
                break;
            }
            end++;
        }
        const char *trim = end;
        while (trim > p && (trim[-1] == ' ' || trim[-1] == '\t')) trim--;
        if (trim > p) {
            char *one = strndup(p, (size_t)(trim - p));
            if (one) {
                float tpx = px;
                hb_feature_t feats[MAX_HB_FEATURES];
                unsigned fcount = 0;
                FcPattern *pat = pattern_from_spec(one, s, !custom, &tpx, feats, &fcount);
                FcResult r;
                FcPattern *match = FcFontMatch(NULL, pat, &r);
                int f = match ? open_font(match, (s & 1) && !custom, (s & 2) && !custom, tpx, feats, fcount) : -1;
                if (match) FcPatternDestroy(match);
                FcPatternDestroy(pat);
                free(one);
                if (f >= 0) style_fonts[s][style_font_count[s]++] = (uint32_t)f;
            }
        }
        p = *end ? end + 1 : end;
    }
    if (style_font_count[s] == 0 && s != 0 && style_font_count[0] > 0) {
        style_fonts[s][0] = style_fonts[0][0];
        style_font_count[s] = 1;
    }
    return style_font_count[s] > 0 ? style_fonts[s][0] : 0;
}

static void *preload_worker(void *arg) {
    (void)arg;
    if (!ft && FT_Init_FreeType(&ft)) return NULL;
    free(style_specs[0]);
    style_specs[0] = preload_family ? strdup(preload_family) : NULL;
    px = preload_px;
    style_loaded[0] = false;
    ensure_style(0);
    if (style_font_count[0] > 0) preload_ok = true;
    return NULL;
}

// Start matching and opening the regular font on a background thread while EGL/Wayland initializes.
void kj_fonts_preload(const uint8_t *name, size_t len, float size) {
    if (preload_active || font_count > 0) return;
    free(preload_family);
    preload_family = strndup((const char *)name, len);
    preload_px = size;
    preload_ok = false;
    font_opts_dirty = false;
    if (!pthread_create(&preload_tid, NULL, preload_worker, NULL)) preload_active = true;
}

static void resize_font_face(Font *f, float size) {
    f->scale = 1;
    f->target_px = size;
    if (FT_IS_SCALABLE(f->face)) FT_Set_Char_Size(f->face, 0, (FT_F26Dot6)lroundf(size * 64), 72, 72);
    else if (f->face->num_fixed_sizes > 0) {
        int best = 0;
        for (int i = 1; i < f->face->num_fixed_sizes; i++) {
            float now = f->face->available_sizes[best].y_ppem / 64.f, next = f->face->available_sizes[i].y_ppem / 64.f;
            if (now < size ? next > now : next >= size && next < now) best = i;
        }
        FT_Select_Size(f->face, best);
        float ppem = f->face->available_sizes[best].y_ppem / 64.f;
        f->scale = ppem > 0.0f ? (size / ppem) : 1.0f;
    }
    hb_ft_font_changed(f->hb);
}

static bool opt_eq(const char *a, const uint8_t *b, size_t blen) {
    if (!a || !*a) return blen == 0;
    return strlen(a) == blen && !memcmp(a, b, blen);
}

void kj_fonts_options(const uint8_t *bold, size_t bold_len, const uint8_t *italic, size_t italic_len,
                      const uint8_t *bold_italic, size_t bi_len, const uint8_t *features, size_t feat_len,
                      float dpi, uint32_t scale_filter, bool ligatures) {
    if (preload_active) {
        pthread_join(preload_tid, NULL);
        preload_active = false;
    }
    float ndpi = dpi > 1.0f ? dpi : 96.0f;
    if (opt_eq(style_specs[1], bold, bold_len) && opt_eq(style_specs[2], italic, italic_len) &&
        opt_eq(style_specs[3], bold_italic, bi_len) && opt_eq(cached_features, features, feat_len) &&
        fabsf(current_dpi - ndpi) < 0.01f && current_scale_filter == scale_filter && current_ligatures == ligatures) {
        return;
    }
    free(style_specs[1]); style_specs[1] = bold_len ? strndup((const char *)bold, bold_len) : NULL;
    free(style_specs[2]); style_specs[2] = italic_len ? strndup((const char *)italic, italic_len) : NULL;
    free(style_specs[3]); style_specs[3] = bi_len ? strndup((const char *)bold_italic, bi_len) : NULL;
    free(cached_features); cached_features = feat_len ? strndup((const char *)features, feat_len) : NULL;
    global_feature_count = 0;
    if (feat_len) {
        char *fcopy = strndup((const char *)features, feat_len);
        if (fcopy) { parse_features_str(fcopy, global_features, &global_feature_count); free(fcopy); }
    }
    current_dpi = ndpi;
    current_scale_filter = scale_filter;
    current_ligatures = ligatures;
    font_opts_dirty = true;
    cached_metrics_valid = false;
}

// Load the regular style of a font; bold/italic styles load lazily on first use.
bool kj_fonts(const uint8_t *name, size_t len, float size, bool fresh, KjMetrics *m) {
    if (preload_active) {
        pthread_join(preload_tid, NULL);
        preload_active = false;
    }
    bool same_family = style_loaded[0] && style_font_count[0] > 0 && style_specs[0] &&
                       strlen(style_specs[0]) == len && !memcmp(style_specs[0], name, len);
    if (!fresh && same_family && !font_opts_dirty) {
        preload_ok = false;
        if (fabsf(size - px) <= 0.01f && cached_metrics_valid) {
            *m = cached_metrics;
            return m->width > 0 && m->height > 0;
        }
        if (fabsf(size - px) > 0.01f) {
            px = size;
            for (uint32_t i = 0; i < font_count; i++) resize_font_face(fonts[i], size);
        }
    } else {
        preload_ok = false;
        font_opts_dirty = false;
        cached_metrics_valid = false;
        if (!ft && FT_Init_FreeType(&ft)) return false;
        if (fresh) FcInitReinitialize();
        for (uint32_t i = 0; i < font_count; i++) close_font(fonts[i]);
        font_count = 0;
        for (int i = 0; i < 4; i++) {
            if (fallbacks[i]) FcFontSetDestroy(fallbacks[i]);
            fallbacks[i] = NULL;
            style_loaded[i] = false;
            style_font_count[i] = 0;
        }
        if (color_fallbacks) { FcFontSetDestroy(color_fallbacks); color_fallbacks = NULL; }
        free(style_specs[0]);
        style_specs[0] = strndup((const char *)name, len);
        px = size;
        ensure_style(0);
        if (style_font_count[0] == 0) return false;
    }
    Font *primary = fonts[style_fonts[0][0]];
    FT_Face f = primary->face;
    float k = primary->scale;
    float em = (FT_IS_SCALABLE(f) && f->units_per_EM > 0) ? (px / f->units_per_EM) : 1.0f;
    m->not_monospace = 0;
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
        float ai = advance(f, 'i'), aw = advance(f, 'W');
        if (ai > 0 && aw > 0 && fabsf(aw - ai) > 0.5f) m->not_monospace = 1;
    } else {
        FT_Size_Metrics *s = &f->size->metrics;
        m->ascent = s->ascender / 64.f * k; m->descent = -s->descender / 64.f * k; m->height = s->height / 64.f * k;
        m->width = s->max_advance / 64.f * k; m->underline = 1; m->thickness = 1; m->strike = m->ascent * 0.3f;
    }
    cached_metrics = *m;
    cached_metrics_valid = true;
    return m->width > 0 && m->height > 0;
}

// Find a font for a code point. Searches explicit primary+fallback fonts first, then color emoji fonts (when want_color), then FcFontSort.
uint64_t kj_find(uint32_t style, uint32_t cp, bool want_color) {
    uint32_t s = style & 3;
    ensure_style(s);
    uint64_t first_fallback = 0;
    for (uint32_t i = 0; i < style_font_count[s]; i++) {
        uint32_t fi = style_fonts[s][i];
        if (fi >= font_count || !fonts[fi]) continue;
        uint32_t g = FT_Get_Char_Index(fonts[fi]->face, cp);
        if (!g) continue;
        if (want_color ? fonts[fi]->color : !fonts[fi]->color) return ((uint64_t)fi << 32) | g;
        if (!first_fallback) first_fallback = ((uint64_t)fi << 32) | g;
    }
    // Search dedicated color emoji fonts before trimmed FcFontSort so DejaVu/Nerd fonts never hide color emojis.
    if (want_color) {
        if (!color_fallbacks) {
            FcPattern *ep = FcNameParse((const FcChar8 *)"emoji");
            if (!ep) ep = FcPatternCreate();
            FcPatternAddBool(ep, FC_COLOR, FcTrue);
            FcPatternAddDouble(ep, FC_PIXEL_SIZE, px);
            FcConfigSubstitute(NULL, ep, FcMatchPattern);
            FcDefaultSubstitute(ep);
            FcResult er;
            color_fallbacks = FcFontSort(NULL, ep, FcFalse, NULL, &er);
            FcPatternDestroy(ep);
        }
        if (color_fallbacks) {
            for (int i = 0; i < color_fallbacks->nfont; i++) {
                FcPattern *p = color_fallbacks->fonts[i];
                FcBool color = FcFalse;
                FcPatternGetBool(p, FC_COLOR, 0, &color);
                if (!color) continue;
                FcCharSet *chars;
                if (FcPatternGetCharSet(p, FC_CHARSET, 0, &chars) != FcResultMatch || !FcCharSetHasChar(chars, cp)) continue;
                int f = open_font(p, false, false, px, NULL, 0);
                if (f < 0) continue;
                uint32_t found = FT_Get_Char_Index(fonts[f]->face, cp);
                if (found) return ((uint64_t)(uint32_t)f << 32) | found;
            }
        }
    }
    FcFontSet **set = &fallbacks[s];
    if (!*set) {
        const char *spec = (s != 0 && style_specs[s] && style_specs[s][0]) ? style_specs[s] : (style_specs[0] ? style_specs[0] : "monospace");
        const char *comma = strchr(spec, ',');
        char *first = comma ? strndup(spec, (size_t)(comma - spec)) : strdup(spec);
        if (!first) return first_fallback;
        float tpx = px;
        hb_feature_t dummy[MAX_HB_FEATURES];
        unsigned dc = 0;
        FcPattern *p = pattern_from_spec(first, s, s != 0 && !(style_specs[s] && style_specs[s][0]), &tpx, dummy, &dc);
        free(first);
        FcResult r;
        *set = FcFontSort(NULL, p, FcTrue, NULL, &r);
        FcPatternDestroy(p);
        if (!*set) return first_fallback;
    }
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < (*set)->nfont; i++) {
            FcPattern *p = (*set)->fonts[i];
            FcCharSet *chars;
            if (FcPatternGetCharSet(p, FC_CHARSET, 0, &chars) != FcResultMatch || !FcCharSetHasChar(chars, cp)) continue;
            FcBool color = FcFalse;
            FcPatternGetBool(p, FC_COLOR, 0, &color);
            if (pass == 0 && (want_color ? !color : color)) continue;
            int f = open_font(p, s & 1, s & 2, px, NULL, 0);
            if (f < 0) continue;
            uint32_t found = FT_Get_Char_Index(fonts[f]->face, cp);
            if (found) return ((uint64_t)(uint32_t)f << 32) | found;
        }
    }
    return first_fallback;
}

// Shape text with one font using its OpenType fontfeatures + global features.
uint32_t kj_shape(uint32_t font, const uint32_t *text, size_t len, uint32_t *glyphs, size_t room, uint32_t *clusters, size_t room2, float *xs, size_t room3, float *ys, size_t room4) {
    if (font >= font_count || !fonts[font] || !glyphs || !clusters || !xs || !ys) return 0;
    size_t max_out = room;
    if (room2 < max_out) max_out = room2;
    if (room3 < max_out) max_out = room3;
    if (room4 < max_out) max_out = room4;
    if (max_out == 0) return 0;
    if (!shape_buffer) shape_buffer = hb_buffer_create();
    hb_buffer_clear_contents(shape_buffer);
    hb_buffer_add_utf32(shape_buffer, text, len, 0, len);
    hb_buffer_guess_segment_properties(shape_buffer);
    hb_feature_t feats[MAX_HB_FEATURES * 2 + 4];
    unsigned fc = 0;
    if (!current_ligatures) {
        hb_feature_from_string("-liga", 5, &feats[fc++]);
        hb_feature_from_string("-clig", 5, &feats[fc++]);
        hb_feature_from_string("-calt", 5, &feats[fc++]);
    }
    for (unsigned i = 0; i < global_feature_count; i++) feats[fc++] = global_features[i];
    Font *f = fonts[font];
    for (unsigned i = 0; i < f->feature_count; i++) feats[fc++] = f->features[i];
    hb_shape(f->hb, shape_buffer, fc ? feats : NULL, fc);
    unsigned n = 0;
    hb_glyph_info_t *info = hb_buffer_get_glyph_infos(shape_buffer, &n);
    hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(shape_buffer, &n);
    if (n > max_out) n = (unsigned)max_out;
    float sc = FT_IS_SCALABLE(f->face) ? 1.0f : f->scale;
    float x = 0, y = 0;
    for (unsigned i = 0; i < n; i++) {
        glyphs[i] = info[i].codepoint;
        clusters[i] = info[i].cluster;
        xs[i] = x + pos[i].x_offset / 64.f * sc;
        ys[i] = y - pos[i].y_offset / 64.f * sc;
        x += pos[i].x_advance / 64.f * sc;
        y -= pos[i].y_advance / 64.f * sc;
    }
    return n;
}

static uint8_t *drawn;
static size_t drawn_cap;
static size_t drawn_len;

static uint8_t *room_for(size_t n) {
    if (n > drawn_cap) {
        size_t next_cap = n * 2;
        uint8_t *next = realloc(drawn, next_cap);
        if (!next) { drawn_len = 0; return NULL; }
        drawn = next;
        drawn_cap = next_cap;
    }
    drawn_len = n;
    return drawn;
}

static inline const uint8_t *bitmap_row(const FT_Bitmap *b, uint32_t y) {
    if (b->pitch >= 0) return b->buffer + (ptrdiff_t)y * b->pitch;
    return b->buffer + (ptrdiff_t)(b->rows - 1 - y) * (-(ptrdiff_t)b->pitch);
}

static float sinc(float x) {
    if (fabsf(x) < 1e-5f) return 1.0f;
    float px_ = (float)M_PI * x;
    return sinf(px_) / px_;
}

static float kernel_weight(float x, uint32_t filter, float *radius) {
    float ax = fabsf(x);
    switch (filter) {
    case 2: { // Mitchell-Netravali bicubic (B=1/3, C=1/3)
        *radius = 2.0f;
        if (ax >= 2.0f) return 0.0f;
        if (ax < 1.0f) return ((7.0f / 6.0f) * ax * ax * ax - 2.0f * ax * ax + 8.0f / 9.0f);
        return ((-7.0f / 18.0f) * ax * ax * ax + 2.0f * ax * ax - (10.0f / 3.0f) * ax + 16.0f / 9.0f);
    }
    case 3: // Lanczos2
        *radius = 2.0f;
        return ax < 2.0f ? sinc(ax) * sinc(ax * 0.5f) : 0.0f;
    case 4: // Lanczos3
        *radius = 3.0f;
        return ax < 3.0f ? sinc(ax) * sinc(ax / 3.0f) : 0.0f;
    default: // Bilinear
        *radius = 1.0f;
        return ax < 1.0f ? 1.0f - ax : 0.0f;
    }
}

static void resample_bgra_to_rgba(const FT_Bitmap *b, uint32_t tw, uint32_t th, uint8_t *to, uint32_t filter) {
    uint32_t w = b->width, h = b->rows;
    if (filter == 1) { // Nearest
        for (uint32_t y = 0; y < th; y++) {
            uint32_t sy = (uint32_t)((uint64_t)y * h / th);
            const uint8_t *row = bitmap_row(b, sy);
            for (uint32_t x = 0; x < tw; x++) {
                uint32_t sx = (uint32_t)((uint64_t)x * w / tw);
                const uint8_t *s = row + (size_t)sx * 4;
                uint8_t *d = to + ((size_t)y * tw + x) * 4;
                d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = s[3];
            }
        }
        return;
    }
    if (filter == 0) { // Box average
        for (uint32_t y = 0; y < th; y++) {
            uint32_t y0 = (uint64_t)y * h / th, y1 = (uint64_t)(y + 1) * h / th;
            if (y1 <= y0) y1 = y0 + 1;
            for (uint32_t x = 0; x < tw; x++) {
                uint32_t x0 = (uint64_t)x * w / tw, x1 = (uint64_t)(x + 1) * w / tw, sum[4] = {0};
                if (x1 <= x0) x1 = x0 + 1;
                for (uint32_t v = y0; v < y1; v++) {
                    const uint8_t *row = bitmap_row(b, v);
                    for (uint32_t u = x0; u < x1; u++) for (int c = 0; c < 4; c++) sum[c] += row[(size_t)u * 4 + c];
                }
                uint32_t n = (y1 - y0) * (x1 - x0);
                uint8_t *p = to + ((size_t)y * tw + x) * 4;
                p[0] = sum[2] / n; p[1] = sum[1] / n; p[2] = sum[0] / n; p[3] = sum[3] / n;
            }
        }
        return;
    }
    // Separable filtered resample (bilinear / bicubic / lanczos2 / lanczos3).
    float rad = 1.0f;
    kernel_weight(0.0f, filter, &rad);
    float *tmp = malloc((size_t)tw * h * 4 * sizeof(float));
    if (!tmp) { resample_bgra_to_rgba(b, tw, th, to, 0); return; }
    float scale_x = (float)w / (float)tw;
    float support_x = rad * fmaxf(scale_x, 1.0f);
    float inv_sx = fminf(1.0f / scale_x, 1.0f);
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t *row = bitmap_row(b, y);
        for (uint32_t x = 0; x < tw; x++) {
            float cx = ((float)x + 0.5f) * scale_x - 0.5f;
            int x0 = (int)floorf(cx - support_x), x1 = (int)ceilf(cx + support_x);
            if (x0 < 0) x0 = 0;
            if (x1 >= (int)w) x1 = (int)w - 1;
            float acc[4] = {0}, wsum = 0;
            for (int sx = x0; sx <= x1; sx++) {
                float r2;
                float wt = kernel_weight((sx - cx) * inv_sx, filter, &r2);
                const uint8_t *s = row + (size_t)sx * 4;
                acc[0] += s[2] * wt; acc[1] += s[1] * wt; acc[2] += s[0] * wt; acc[3] += s[3] * wt;
                wsum += wt;
            }
            float *d = tmp + ((size_t)y * tw + x) * 4;
            float inv = wsum > 1e-6f ? 1.0f / wsum : 0.0f;
            for (int c = 0; c < 4; c++) d[c] = acc[c] * inv;
        }
    }
    float scale_y = (float)h / (float)th;
    float support_y = rad * fmaxf(scale_y, 1.0f);
    float inv_sy = fminf(1.0f / scale_y, 1.0f);
    for (uint32_t y = 0; y < th; y++) {
        float cy = ((float)y + 0.5f) * scale_y - 0.5f;
        int y0 = (int)floorf(cy - support_y), y1 = (int)ceilf(cy + support_y);
        if (y0 < 0) y0 = 0;
        if (y1 >= (int)h) y1 = (int)h - 1;
        for (uint32_t x = 0; x < tw; x++) {
            float acc[4] = {0}, wsum = 0;
            for (int sy = y0; sy <= y1; sy++) {
                float r2;
                float wt = kernel_weight((sy - cy) * inv_sy, filter, &r2);
                const float *s = tmp + ((size_t)sy * tw + x) * 4;
                for (int c = 0; c < 4; c++) acc[c] += s[c] * wt;
                wsum += wt;
            }
            uint8_t *d = to + ((size_t)y * tw + x) * 4;
            float inv = wsum > 1e-6f ? 1.0f / wsum : 0.0f;
            float va = acc[3] * inv;
            uint8_t a = (uint8_t)(va < 0 ? 0 : (va > 255 ? 255 : lroundf(va)));
            d[3] = a;
            // Clamp premultiplied RGB to [0, alpha] so Lanczos/bicubic ringing never produces glowing halos.
            for (int c = 0; c < 3; c++) {
                float v = acc[c] * inv;
                long iv = v < 0 ? 0 : (v > 255 ? 255 : lroundf(v));
                if (iv > a) iv = a;
                d[c] = (uint8_t)iv;
            }
        }
    }
    free(tmp);
}

// Draw a glyph. `fit_w` and `fit_h` are the largest size, or 0. Then kj_glyph_take copies the pixels.
bool kj_glyph(uint32_t font, uint32_t glyph, float shift, float fit_w, float fit_h, KjGlyph *out) {
    if (font >= font_count || !fonts[font]) return false;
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
    if (!w || !h || !b->buffer) return true;
    if (out->color) {
        if (fit_w > 0 && w * k > fit_w) k = fit_w / w;
        if (fit_h > 0 && h * k > fit_h) k = fit_h / h;
        uint32_t tw = fmaxf(1, roundf(w * k)), th = fmaxf(1, roundf(h * k));
        uint8_t *to = room_for((size_t)tw * th * 4);
        if (!to) return false;
        resample_bgra_to_rgba(b, tw, th, to, current_scale_filter);
        out->w = tw; out->h = th;
        out->left = roundf(out->left * k); out->top = roundf(out->top * k);
        return true;
    }
    uint8_t *to = room_for((size_t)w * h);
    if (!to) return false;
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t *from = bitmap_row(b, y);
        uint8_t *dst = to + (size_t)y * w;
        if (b->pixel_mode == FT_PIXEL_MODE_MONO) {
            for (uint32_t x = 0; x < w; x++) dst[x] = from[x / 8] & (128 >> (x % 8)) ? 255 : 0;
        } else if (b->pixel_mode == FT_PIXEL_MODE_GRAY2) {
            for (uint32_t x = 0; x < w; x++) dst[x] = (uint8_t)(((from[x / 4] >> (6 - (x % 4) * 2)) & 3) * 85);
        } else if (b->pixel_mode == FT_PIXEL_MODE_GRAY4) {
            for (uint32_t x = 0; x < w; x++) dst[x] = (uint8_t)(((from[x / 2] >> (4 - (x % 2) * 4)) & 15) * 17);
        } else {
            memcpy(dst, from, w);
        }
    }
    return true;
}

void kj_glyph_take(uint8_t *to, size_t room) {
    if (drawn && room > 0) {
        size_t n = room < drawn_len ? room : drawn_len;
        memcpy(to, drawn, n);
    }
}
bool kj_font_own(uint32_t font) {
    for (int i = 0; i < 4; i++) if (style_loaded[i] && style_font_count[i] > 0 && style_fonts[i][0] == font) return true;
    return false;
}
bool kj_font_color(uint32_t font) { return font < font_count && fonts[font] ? fonts[font]->color : false; }
// The advance of a glyph in pixels.
float kj_advance(uint32_t font, uint32_t glyph) {
    if (font >= font_count || !fonts[font]) return 0;
    if (FT_Load_Glyph(fonts[font]->face, glyph, FT_LOAD_NO_HINTING | (fonts[font]->color ? FT_LOAD_COLOR : 0))) return 0;
    return fonts[font]->face->glyph->advance.x / 64.f * fonts[font]->scale;
}
