#include "font.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FT_Library g_ft = NULL;
static FT_Face g_faces[FONT_COUNT];
static int g_cur_px[FONT_COUNT];

/* Simple open-addressed glyph cache so rendering pages on the 1 GHz Kindle is instant */
#define GLYPH_CACHE_SIZE 2048

typedef struct {
    uint32_t key; /* hash of style, px, codepoint */
    uint32_t codepoint;
    uint16_t px;
    uint8_t  style;
    uint8_t  used;
    int16_t  left, top, advance;
    uint16_t w, h;
    uint8_t *bitmap;
} CachedGlyph;

static CachedGlyph g_cache[GLYPH_CACHE_SIZE];

static const char *CANDIDATES[FONT_COUNT][6] = {
    [FONT_SERIF_REG] = {
        "/usr/java/lib/fonts/Bookerly-Regular.ttf",
        "/usr/java/lib/fonts/Baskerville-Regular.ttf",
        "/usr/share/fonts/noto/NotoSerif-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSerif.ttf",
        "/usr/share/fonts/liberation/LiberationSerif-Regular.ttf",
        NULL
    },
    [FONT_SERIF_BOLD] = {
        "/usr/java/lib/fonts/Bookerly-Bold.ttf",
        "/usr/java/lib/fonts/Baskerville-Bold.ttf",
        "/usr/share/fonts/noto/NotoSerif-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSerif-Bold.ttf",
        "/usr/share/fonts/liberation/LiberationSerif-Bold.ttf",
        NULL
    },
    [FONT_SERIF_ITALIC] = {
        "/usr/java/lib/fonts/Bookerly-Italic.ttf",
        "/usr/java/lib/fonts/Baskerville-Italic.ttf",
        "/usr/share/fonts/noto/NotoSerif-Italic.ttf",
        "/usr/share/fonts/TTF/DejaVuSerif-Italic.ttf",
        "/usr/share/fonts/liberation/LiberationSerif-Italic.ttf",
        NULL
    },
    [FONT_DISPLAY_BOLD] = {
        "/usr/java/lib/fonts/BookerlyDisplay-Bold.ttf",
        "/usr/java/lib/fonts/Baskerville-Bold.ttf",
        "/usr/share/fonts/noto/NotoSerif-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSerif-Bold.ttf",
        "/usr/share/fonts/liberation/LiberationSerif-Bold.ttf",
        NULL
    },
    [FONT_SANS_REG] = {
        "/usr/java/lib/fonts/Amazon-Ember-Regular.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
        NULL
    },
    [FONT_SANS_BOLD] = {
        "/usr/java/lib/fonts/Amazon-Ember-Bold.ttf",
        "/usr/share/fonts/noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Bold.ttf",
        NULL
    }
};

static uint32_t utf8_next(const char **p) {
    const unsigned char *s = (const unsigned char *)(*p);
    if (*s == 0) return 0;
    uint32_t cp;
    if (s[0] < 0x80) {
        cp = s[0];
        *p += 1;
    } else if ((s[0] & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
        cp = ((uint32_t)(s[0] & 0x1F) << 6) | (s[1] & 0x3F);
        *p += 2;
    } else if ((s[0] & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        cp = ((uint32_t)(s[0] & 0x0F) << 12) | ((uint32_t)(s[1] & 0x3F) << 6) | (s[2] & 0x3F);
        *p += 3;
    } else if ((s[0] & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        cp = ((uint32_t)(s[0] & 0x07) << 18) | ((uint32_t)(s[1] & 0x3F) << 12) |
             ((uint32_t)(s[2] & 0x3F) << 6) | (s[3] & 0x3F);
        *p += 4;
    } else {
        cp = '?';
        *p += 1;
    }
    return cp;
}

int font_init(void) {
    if (FT_Init_FreeType(&g_ft)) {
        fprintf(stderr, "FT_Init_FreeType failed\n");
        return -1;
    }
    memset(g_faces, 0, sizeof(g_faces));
    memset(g_cur_px, 0, sizeof(g_cur_px));
    memset(g_cache, 0, sizeof(g_cache));

    for (int i = 0; i < FONT_COUNT; i++) {
        for (int j = 0; CANDIDATES[i][j]; j++) {
            if (FT_New_Face(g_ft, CANDIDATES[i][j], 0, &g_faces[i]) == 0) {
                break;
            }
        }
        if (!g_faces[i] && i > 0 && g_faces[0]) {
            g_faces[i] = g_faces[0];
        }
        if (!g_faces[i]) {
            fprintf(stderr, "Failed to load any font for style %d\n", i);
            return -1;
        }
    }
    return 0;
}

void font_shutdown(void) {
    for (int i = 0; i < GLYPH_CACHE_SIZE; i++) {
        free(g_cache[i].bitmap);
        g_cache[i].bitmap = NULL;
    }
    for (int i = 0; i < FONT_COUNT; i++) {
        if (g_faces[i]) {
            /* Avoid double-free if fallback reused g_faces[0] */
            int dup = 0;
            for (int k = 0; k < i; k++) if (g_faces[k] == g_faces[i]) dup = 1;
            if (!dup) FT_Done_Face(g_faces[i]);
            g_faces[i] = NULL;
        }
    }
    if (g_ft) {
        FT_Done_FreeType(g_ft);
        g_ft = NULL;
    }
}

static CachedGlyph *get_glyph(FontStyle style, int px, uint32_t cp) {
    if (style < 0 || style >= FONT_COUNT) style = FONT_SERIF_REG;
    uint32_t h = (cp * 2654435761U) ^ ((uint32_t)px * 40503U) ^ ((uint32_t)style * 97U);
    int slot = (int)(h & (GLYPH_CACHE_SIZE - 1));
    CachedGlyph *cg = &g_cache[slot];
    if (cg->used && cg->codepoint == cp && cg->px == (uint16_t)px && cg->style == (uint8_t)style) {
        return cg;
    }

    FT_Face face = g_faces[style];
    if (g_cur_px[style] != px) {
        FT_Set_Pixel_Sizes(face, 0, (FT_UInt)px);
        g_cur_px[style] = px;
    }
    if (FT_Load_Char(face, cp, FT_LOAD_RENDER | FT_LOAD_TARGET_NORMAL) != 0) {
        return NULL;
    }
    FT_GlyphSlot gs = face->glyph;
    free(cg->bitmap);
    cg->bitmap = NULL;
    cg->used = 1;
    cg->codepoint = cp;
    cg->px = (uint16_t)px;
    cg->style = (uint8_t)style;
    cg->left = (int16_t)gs->bitmap_left;
    cg->top = (int16_t)gs->bitmap_top;
    cg->advance = (int16_t)(gs->advance.x >> 6);
    cg->w = (uint16_t)gs->bitmap.width;
    cg->h = (uint16_t)gs->bitmap.rows;

    if (cg->w > 0 && cg->h > 0) {
        size_t sz = (size_t)cg->w * cg->h;
        cg->bitmap = (uint8_t *)malloc(sz);
        if (cg->bitmap) {
            for (int row = 0; row < cg->h; row++) {
                memcpy(cg->bitmap + (size_t)row * cg->w,
                       gs->bitmap.buffer + row * gs->bitmap.pitch, cg->w);
            }
        }
    }
    return cg;
}

int font_measure_n(FontStyle style, int px, const char *utf8, int nbytes) {
    if (!utf8) return 0;
    const char *p = utf8;
    const char *end = utf8 + nbytes;
    int w = 0;
    while (p < end && *p) {
        uint32_t cp = utf8_next(&p);
        if (cp == '\n' || cp == '\r') continue;
        CachedGlyph *cg = get_glyph(style, px, cp);
        if (cg) w += cg->advance;
    }
    return w;
}

int font_measure(FontStyle style, int px, const char *utf8) {
    if (!utf8) return 0;
    return font_measure_n(style, px, utf8, (int)strlen(utf8));
}

int font_draw(FontStyle style, int px, int x, int baseline_y, uint8_t color, const char *utf8, int max_x) {
    if (!utf8) return x;
    const char *p = utf8;
    int cx = x;
    while (*p) {
        uint32_t cp = utf8_next(&p);
        if (cp == '\n' || cp == '\r') continue;
        CachedGlyph *cg = get_glyph(style, px, cp);
        if (!cg) continue;
        if (max_x > 0 && cx + cg->advance > max_x) break;
        if (cg->bitmap) {
            int gx0 = cx + cg->left;
            int gy0 = baseline_y - cg->top;
            for (int row = 0; row < cg->h; row++) {
                int py = gy0 + row;
                if ((unsigned)py >= SCREEN_H) continue;
                const uint8_t *src = cg->bitmap + (size_t)row * cg->w;
                for (int col = 0; col < cg->w; col++) {
                    uint8_t a = src[col];
                    if (a) fb_blend_pixel(gx0 + col, py, color, a);
                }
            }
        }
        cx += cg->advance;
    }
    return cx;
}

void font_draw_centered(FontStyle style, int px, int x0, int x1, int baseline_y, uint8_t color, const char *utf8) {
    int w = font_measure(style, px, utf8);
    int x = x0 + ((x1 - x0) - w) / 2;
    if (x < x0) x = x0;
    font_draw(style, px, x, baseline_y, color, utf8, x1);
}

void font_draw_right(FontStyle style, int px, int right_x, int baseline_y, uint8_t color, const char *utf8) {
    int w = font_measure(style, px, utf8);
    font_draw(style, px, right_x - w, baseline_y, color, utf8, right_x + 4);
}

void font_draw_ellipsize(FontStyle style, int px, int x, int baseline_y, int max_w, uint8_t color, const char *utf8) {
    if (!utf8) return;
    if (font_measure(style, px, utf8) <= max_w) {
        font_draw(style, px, x, baseline_y, color, utf8, x + max_w);
        return;
    }
    int ell_w = font_measure(style, px, "...");
    int limit = max_w - ell_w;
    if (limit < 0) limit = 0;
    const char *p = utf8;
    int w = 0;
    const char *cut = utf8;
    while (*p) {
        const char *prev = p;
        uint32_t cp = utf8_next(&p);
        CachedGlyph *cg = get_glyph(style, px, cp);
        int adv = cg ? cg->advance : 0;
        if (w + adv > limit) {
            cut = prev;
            break;
        }
        w += adv;
        cut = p;
    }
    char buf[512];
    int len = (int)(cut - utf8);
    if (len > (int)sizeof(buf) - 5) len = (int)sizeof(buf) - 5;
    memcpy(buf, utf8, (size_t)len);
    memcpy(buf + len, "...", 4);
    font_draw(style, px, x, baseline_y, color, buf, x + max_w + 4);
}

int font_draw_wrapped(FontStyle style, int px, int x, int y, int max_w, int line_h, int max_lines, uint8_t color, const char *utf8) {
    if (!utf8 || !*utf8) return 0;
    int lines = 0;
    const char *p = utf8;
    char line[512];

    while (*p && (max_lines <= 0 || lines < max_lines)) {
        while (*p == ' ') p++;
        if (!*p) break;

        const char *line_start = p;
        const char *last_space = NULL;
        int w = 0;
        while (*p && *p != '\n') {
            const char *cur = p;
            uint32_t cp = utf8_next(&p);
            if (cp == ' ') last_space = cur;
            CachedGlyph *cg = get_glyph(style, px, cp);
            int adv = cg ? cg->advance : 0;
            if (w + adv > max_w && cur > line_start) {
                if (last_space && last_space > line_start) {
                    p = last_space;
                } else {
                    p = cur;
                }
                break;
            }
            w += adv;
        }
        int len = (int)(p - line_start);
        if (len >= (int)sizeof(line)) len = (int)sizeof(line) - 1;
        memcpy(line, line_start, (size_t)len);
        line[len] = '\0';

        if (max_lines > 0 && lines == max_lines - 1 && *p && *p != '\n') {
            font_draw_ellipsize(style, px, x, y + lines * line_h, max_w, color, line);
        } else {
            font_draw(style, px, x, y + lines * line_h, color, line, x + max_w + 4);
        }
        lines++;
        if (*p == '\n') p++;
    }
    return lines;
}
