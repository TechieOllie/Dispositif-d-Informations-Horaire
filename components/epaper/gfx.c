#include "gfx.h"

#include <stdint.h>
#include <string.h>

#include "epaper.h"

extern const uint8_t gfx_font5x7[256 * 5];

void gfx_clear(gfx_color_t color)
{
    memset(epaper_framebuffer(), color == GFX_WHITE ? 0xFF : 0x00, EPAPER_BUFFER_SIZE);
}

void gfx_pixel(int x, int y, gfx_color_t color)
{
    if (x < 0 || x >= EPAPER_WIDTH || y < 0 || y >= EPAPER_HEIGHT) {
        return;
    }
    uint8_t *byte = &epaper_framebuffer()[y * (EPAPER_WIDTH / 8) + x / 8];
    uint8_t bit = 0x80 >> (x % 8);
    if (color == GFX_WHITE) {
        *byte |= bit;
    } else {
        *byte &= ~bit;
    }
}

void gfx_fill_rect(int x, int y, int w, int h, gfx_color_t color)
{
    for (int j = y; j < y + h; j++) {
        for (int i = x; i < x + w; i++) {
            gfx_pixel(i, j, color);
        }
    }
}

void gfx_hline(int x, int y, int w, gfx_color_t color)
{
    gfx_fill_rect(x, y, w, 1, color);
}

void gfx_rect(int x, int y, int w, int h, gfx_color_t color)
{
    gfx_hline(x, y, w, color);
    gfx_hline(x, y + h - 1, w, color);
    gfx_fill_rect(x, y, 1, h, color);
    gfx_fill_rect(x + w - 1, y, 1, h, color);
}

static void draw_char(int x, int y, unsigned char c, int scale, gfx_color_t color)
{
    const uint8_t *glyph = &gfx_font5x7[c * 5];
    for (int col = 0; col < 5; col++) {
        for (int row = 0; row < 8; row++) {
            if (glyph[col] & (1 << row)) {
                gfx_fill_rect(x + col * scale, y + row * scale, scale, scale, color);
            }
        }
    }
}

void gfx_text(int x, int y, const char *text, int scale, gfx_color_t color)
{
    for (; *text && *text != '\n'; text++) {
        draw_char(x, y, (unsigned char)*text, scale, color);
        x += GFX_CHAR_W * scale;
    }
}

int gfx_text_width(const char *text, int scale)
{
    int n = 0;
    while (text[n] && text[n] != '\n') {
        n++;
    }
    return n > 0 ? (n * GFX_CHAR_W - 1) * scale : 0;
}

void gfx_text_centered(int y, const char *text, int scale, gfx_color_t color)
{
    gfx_text((EPAPER_WIDTH - gfx_text_width(text, scale)) / 2, y, text, scale, color);
}
