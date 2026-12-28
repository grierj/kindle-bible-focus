#ifndef FONT_H
#define FONT_H

#include "fb.h"
#include <stdint.h>

typedef enum {
    FONT_SERIF_REG = 0,
    FONT_SERIF_BOLD,
    FONT_SERIF_ITALIC,
    FONT_DISPLAY_BOLD,
    FONT_SANS_REG,
    FONT_SANS_BOLD,
    FONT_COUNT
} FontStyle;

int font_init(void);
void font_shutdown(void);

/* Measure UTF-8 string width in pixels at given pixel size. */
int font_measure(FontStyle style, int px, const char *utf8);

/* Measure first n bytes of UTF-8 string. */
int font_measure_n(FontStyle style, int px, const char *utf8, int nbytes);

/* Draw UTF-8 string at (x, baseline_y), returning advance x. Clipped to max_x if > 0. */
int font_draw(FontStyle style, int px, int x, int baseline_y, uint8_t color, const char *utf8, int max_x);

/* Draw UTF-8 string centered horizontally in [x0, x1]. */
void font_draw_centered(FontStyle style, int px, int x0, int x1, int baseline_y, uint8_t color, const char *utf8);

/* Draw UTF-8 string right-aligned ending at right_x. */
void font_draw_right(FontStyle style, int px, int right_x, int baseline_y, uint8_t color, const char *utf8);

/* Draw UTF-8 string truncated with "..." if wider than max_w. */
void font_draw_ellipsize(FontStyle style, int px, int x, int baseline_y, int max_w, uint8_t color, const char *utf8);

/* Helper: wrap text into lines for a given width. Returns number of lines drawn, updates y. */
int font_draw_wrapped(FontStyle style, int px, int x, int y, int max_w, int line_h, int max_lines, uint8_t color, const char *utf8);

#endif
