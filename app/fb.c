#include "fb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t g_canvas[SCREEN_W * SCREEN_H];

#ifdef KINDLE_BUILD
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>

/* Exact Kindle PW3 (Wario, i.MX6SL, Linux 3.0.35) mxcfb structs */
#define UPDATE_MODE_PARTIAL 0
#define UPDATE_MODE_FULL    1
#define WAVEFORM_MODE_DU    1
#define WAVEFORM_MODE_GC16  2
#define WAVEFORM_MODE_GL16  5
#define WAVEFORM_MODE_REAGL 8
#define TEMP_USE_PAPYRUS    4097
#define MXCFB_SEND_UPDATE   1078478382U
#define MXCFB_WAIT_FOR_UPDATE_COMPLETE 3221767727U

struct mxcfb_rect {
    uint32_t top;
    uint32_t left;
    uint32_t width;
    uint32_t height;
};

struct mxcfb_alt_buffer_data {
    uint32_t phys_addr;
    uint32_t width;
    uint32_t height;
    struct mxcfb_rect alt_update_region;
};

struct mxcfb_update_data {
    struct mxcfb_rect update_region;
    uint32_t waveform_mode;
    uint32_t update_mode;
    uint32_t update_marker;
    uint32_t hist_bw_waveform_mode;
    uint32_t hist_gray_waveform_mode;
    int temp;
    unsigned int flags;
    struct mxcfb_alt_buffer_data alt_buffer_data;
};

struct mxcfb_update_marker_data {
    uint32_t update_marker;
    uint32_t collision_test;
};

static int g_fb_fd = -1;
static uint8_t *g_fb_mem = NULL;
static size_t g_fb_size = 0;
static uint32_t g_fb_stride = 1088;
static uint32_t g_fb_yoffset = 0;
static uint32_t g_marker = 1;
static uint32_t g_last_marker = 0;
static int g_partial_count = 0;
#else
#include <png.h>
#endif

int fb_init(void) {
    memset(g_canvas, COL_WHITE, sizeof(g_canvas));
#ifdef KINDLE_BUILD
    g_fb_fd = open("/dev/fb0", O_RDWR);
    if (g_fb_fd < 0) {
        perror("open /dev/fb0");
        return -1;
    }
    struct fb_fix_screeninfo finfo;
    struct fb_var_screeninfo vinfo;
    if (ioctl(g_fb_fd, FBIOGET_FSCREENINFO, &finfo) == 0) {
        g_fb_size = finfo.smem_len;
        g_fb_stride = finfo.line_length;
    } else {
        g_fb_stride = 1088;
        g_fb_size = g_fb_stride * SCREEN_H * 2;
    }
    if (ioctl(g_fb_fd, FBIOGET_VSCREENINFO, &vinfo) == 0) {
        g_fb_yoffset = vinfo.yoffset;
    }
    g_fb_mem = mmap(NULL, g_fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, g_fb_fd, 0);
    if (g_fb_mem == MAP_FAILED) {
        perror("mmap /dev/fb0");
        g_fb_mem = NULL;
        close(g_fb_fd);
        g_fb_fd = -1;
        return -1;
    }
#endif
    return 0;
}

void fb_shutdown(void) {
#ifdef KINDLE_BUILD
    if (g_fb_mem) {
        munmap(g_fb_mem, g_fb_size);
        g_fb_mem = NULL;
    }
    if (g_fb_fd >= 0) {
        close(g_fb_fd);
        g_fb_fd = -1;
    }
#endif
}

uint8_t *fb_canvas(void) {
    return g_canvas;
}

void fb_clear(uint8_t color) {
    memset(g_canvas, color, sizeof(g_canvas));
}

void fb_set_pixel(int x, int y, uint8_t color) {
    if ((unsigned)x >= SCREEN_W || (unsigned)y >= SCREEN_H) return;
    g_canvas[y * SCREEN_W + x] = color;
}

void fb_blend_pixel(int x, int y, uint8_t color, uint8_t alpha) {
    if ((unsigned)x >= SCREEN_W || (unsigned)y >= SCREEN_H || alpha == 0) return;
    uint8_t *dst = &g_canvas[y * SCREEN_W + x];
    if (alpha == 255) {
        *dst = color;
    } else {
        int inv = 255 - alpha;
        *dst = (uint8_t)((color * alpha + (*dst) * inv) / 255);
    }
}

void fb_fill_rect(int x, int y, int w, int h, uint8_t color) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCREEN_W) w = SCREEN_W - x;
    if (y + h > SCREEN_H) h = SCREEN_H - y;
    if (w <= 0 || h <= 0) return;
    for (int row = y; row < y + h; row++) {
        memset(&g_canvas[row * SCREEN_W + x], color, (size_t)w);
    }
}

void fb_hline(int x, int y, int w, int thickness, uint8_t color) {
    fb_fill_rect(x, y, w, thickness, color);
}

void fb_vline(int x, int y, int h, int thickness, uint8_t color) {
    fb_fill_rect(x, y, thickness, h, color);
}

void fb_draw_rect(int x, int y, int w, int h, int thickness, uint8_t color) {
    fb_hline(x, y, w, thickness, color);
    fb_hline(x, y + h - thickness, w, thickness, color);
    fb_vline(x, y, h, thickness, color);
    fb_vline(x + w - thickness, y, h, thickness, color);
}

void fb_draw_rounded_rect(int x, int y, int w, int h, int r, uint8_t fill, uint8_t border) {
    if (r < 0) r = 0;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    for (int py = 0; py < h; py++) {
        for (int px = 0; px < w; px++) {
            int dx = 0, dy = 0;
            if (px < r) dx = r - px;
            else if (px >= w - r) dx = px - (w - r - 1);
            if (py < r) dy = r - py;
            else if (py >= h - r) dy = py - (h - r - 1);

            int d2 = dx * dx + dy * dy;
            if (dx > 0 && dy > 0) {
                if (d2 > r * r) continue;
                int br = r - 2;
                if (br < 0) br = 0;
                if (d2 >= br * br) fb_set_pixel(x + px, y + py, border);
                else fb_set_pixel(x + px, y + py, fill);
            } else {
                if (px < 2 || px >= w - 2 || py < 2 || py >= h - 2)
                    fb_set_pixel(x + px, y + py, border);
                else
                    fb_set_pixel(x + px, y + py, fill);
            }
        }
    }
}

void fb_draw_checkbox(int x, int y, int size, int checked) {
    fb_draw_rounded_rect(x, y, size, size, 6, checked ? COL_BLACK : COL_WHITE, COL_BLACK);
    if (checked) {
        /* Draw crisp white checkmark */
        int x1 = x + size * 24 / 100, y1 = y + size * 52 / 100;
        int x2 = x + size * 44 / 100, y2 = y + size * 72 / 100;
        int x3 = x + size * 78 / 100, y3 = y + size * 28 / 100;
        for (int t = 0; t <= 100; t++) {
            int ax = x1 + (x2 - x1) * t / 100;
            int ay = y1 + (y2 - y1) * t / 100;
            fb_fill_rect(ax - 2, ay - 2, 5, 5, COL_WHITE);
            int bx = x2 + (x3 - x2) * t / 100;
            int by = y2 + (y3 - y2) * t / 100;
            fb_fill_rect(bx - 2, by - 2, 5, 5, COL_WHITE);
        }
    }
}

void fb_flush_region(int x, int y, int w, int h, RefreshMode mode) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCREEN_W) w = SCREEN_W - x;
    if (y + h > SCREEN_H) h = SCREEN_H - y;
    if (w <= 0 || h <= 0) return;

#ifdef KINDLE_BUILD
    if (!g_fb_mem || g_fb_fd < 0) return;

    /* Periodically trigger a clean full GC16 refresh after 8 partial turns to prevent ghosting */
    if (mode == REFRESH_PARTIAL) {
        g_partial_count++;
        if (g_partial_count >= 8) {
            mode = REFRESH_FULL;
            g_partial_count = 0;
        }
    } else if (mode == REFRESH_FULL) {
        g_partial_count = 0;
    }

    uint8_t *fb_base = g_fb_mem + (size_t)g_fb_yoffset * g_fb_stride;
    for (int row = y; row < y + h; row++) {
        memcpy(fb_base + (size_t)row * g_fb_stride + x, &g_canvas[row * SCREEN_W + x], (size_t)w);
    }

    struct mxcfb_update_data upd;
    memset(&upd, 0, sizeof(upd));
    upd.update_region.left   = (uint32_t)x;
    upd.update_region.top    = (uint32_t)y;
    upd.update_region.width  = (uint32_t)w;
    upd.update_region.height = (uint32_t)h;
    upd.temp                 = TEMP_USE_PAPYRUS;
    upd.update_marker        = g_marker++;
    if (g_marker == 0) g_marker = 1;

    if (mode == REFRESH_FULL) {
        upd.waveform_mode = WAVEFORM_MODE_GC16;
        upd.update_mode   = UPDATE_MODE_FULL;
    } else if (mode == REFRESH_FAST) {
        upd.waveform_mode = WAVEFORM_MODE_DU;
        upd.update_mode   = UPDATE_MODE_PARTIAL;
    } else {
        upd.waveform_mode = WAVEFORM_MODE_REAGL;
        upd.update_mode   = UPDATE_MODE_PARTIAL;
    }

    if (ioctl(g_fb_fd, MXCFB_SEND_UPDATE, &upd) != 0) {
        /* Fallback to GL16 if REAGL rejected */
        upd.waveform_mode = WAVEFORM_MODE_GL16;
        if (ioctl(g_fb_fd, MXCFB_SEND_UPDATE, &upd) == 0) {
            g_last_marker = upd.update_marker;
        }
    } else {
        g_last_marker = upd.update_marker;
    }
#else
    (void)mode;
#endif
}

void fb_wait_complete(void) {
#ifdef KINDLE_BUILD
    if (g_fb_fd < 0 || g_last_marker == 0) return;
    struct mxcfb_update_marker_data mdata;
    memset(&mdata, 0, sizeof(mdata));
    mdata.update_marker = g_last_marker;
    while (ioctl(g_fb_fd, MXCFB_WAIT_FOR_UPDATE_COMPLETE, &mdata) < 0) {
        if (errno == EINTR) continue;
        perror("MXCFB_WAIT_FOR_UPDATE_COMPLETE");
        break;
    }
    g_last_marker = 0;
#endif
}

void fb_flush(RefreshMode mode) {
    fb_flush_region(0, 0, SCREEN_W, SCREEN_H, mode);
}

int fb_save_png(const char *path) {
#ifdef KINDLE_BUILD
    (void)path;
    return -1;
#else
    FILE *fp = fopen(path, "wb");
    if (!fp) return -1;
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) { fclose(fp); return -1; }
    png_infop info = png_create_info_struct(png);
    if (!info || setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        fclose(fp);
        return -1;
    }
    png_init_io(png, fp);
    png_set_IHDR(png, info, SCREEN_W, SCREEN_H, 8, PNG_COLOR_TYPE_GRAY,
                 PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    for (int y = 0; y < SCREEN_H; y++) {
        png_write_row(png, &g_canvas[y * SCREEN_W]);
    }
    png_write_end(png, NULL);
    png_destroy_write_struct(&png, &info);
    fclose(fp);
    return 0;
#endif
}
