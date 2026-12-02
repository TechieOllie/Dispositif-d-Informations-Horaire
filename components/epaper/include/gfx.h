#pragma once

// Minimal drawing into the e-paper framebuffer: rectangles and text in the
// classic 5x7 font (6x8 cell), scaled by an integer factor. ASCII only.

typedef enum {
    GFX_BLACK = 0,
    GFX_WHITE = 1,
} gfx_color_t;

#define GFX_CHAR_W 6  // at scale 1, including spacing
#define GFX_CHAR_H 8

void gfx_clear(gfx_color_t color);
void gfx_pixel(int x, int y, gfx_color_t color);
void gfx_fill_rect(int x, int y, int w, int h, gfx_color_t color);
void gfx_rect(int x, int y, int w, int h, gfx_color_t color);
void gfx_hline(int x, int y, int w, gfx_color_t color);

// Draws `text` with its top-left corner at (x, y); the background is left
// untouched. Stops at the end of the string, or at '\n'.
void gfx_text(int x, int y, const char *text, int scale, gfx_color_t color);
int gfx_text_width(const char *text, int scale);
void gfx_text_centered(int y, const char *text, int scale, gfx_color_t color);
