#ifndef FB_H
#define FB_H

#include <stdint.h>

#define SCREEN_W 1072
#define SCREEN_H 1448

#define COL_BLACK      0
#define COL_DARK      48
#define COL_GRAY     112
#define COL_MUTED    152
#define COL_LIGHT    210
#define COL_FAINT    236
#define COL_WHITE    255

typedef enum {
    REFRESH_PARTIAL = 0,  /* Fast GL16 / REAGL no-flash update for crisp text */
    REFRESH_FULL    = 1,  /* Full GC16 flashing update to clear all ghosting */
    REFRESH_FAST    = 2   /* DU monochrome instant tap feedback */
} RefreshMode;

int  fb_init(void);
void fb_shutdown(void);

uint8_t *fb_canvas(void);
void fb_clear(uint8_t color);
void fb_set_pixel(int x, int y, uint8_t color);
void fb_blend_pixel(int x, int y, uint8_t color, uint8_t alpha);
void fb_fill_rect(int x, int y, int w, int h, uint8_t color);
void fb_draw_rect(int x, int y, int w, int h, int thickness, uint8_t color);
void fb_hline(int x, int y, int w, int thickness, uint8_t color);
void fb_vline(int x, int y, int h, int thickness, uint8_t color);
void fb_draw_rounded_rect(int x, int y, int w, int h, int r, uint8_t fill, uint8_t border);
void fb_draw_checkbox(int x, int y, int size, int checked);

/* Flush canvas to display (or dump PNG on desktop). */
void fb_flush(RefreshMode mode);
void fb_flush_region(int x, int y, int w, int h, RefreshMode mode);
/* Wait for last submitted e-ink waveform update to finish (no-op on desktop). */
void fb_wait_complete(void);

/* Desktop-only: save current canvas to PNG file. */
int fb_save_png(const char *path);

#endif
