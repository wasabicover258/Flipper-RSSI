/*
 * Host canvas: see host_canvas.h. The u8g2 font decoding follows the published u8g2 font
 * format (u8g2_font.c: u8g2_read_font_info, u8g2_font_decode_glyph, u8g2_string_width);
 * written from that description for this preview, not copied.
 * SPDX-License-Identifier: MIT
 */
#include "host_canvas.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_fonts.h" /* generated into build/ */

#define W 128
#define H 64

struct Canvas {
    uint8_t px[H][W];
    Color color;
    const uint8_t* font;
    uint32_t offscreen;
};

Canvas* host_canvas_alloc(void) {
    Canvas* c = calloc(1, sizeof(Canvas));
    c->color = ColorBlack;
    c->font = PREVIEW_FONTS[FontSecondary];
    return c;
}
void host_canvas_free(Canvas* c) {
    free(c);
}
bool host_canvas_pixel(const Canvas* c, int x, int y) {
    return x >= 0 && y >= 0 && x < W && y < H && c->px[y][x];
}
uint32_t host_canvas_offscreen(const Canvas* c) {
    return c->offscreen;
}

void host_canvas_write_pbm(const Canvas* c, const char* path) {
    FILE* f = fopen(path, "wb");
    if(!f) return;
    fprintf(f, "P1\n%d %d\n", W, H);
    for(int y = 0; y < H; y++) {
        for(int x = 0; x < W; x++) fputc(c->px[y][x] ? '1' : '0', f);
        fputc('\n', f);
    }
    fclose(f);
}

static void pset(Canvas* c, int32_t x, int32_t y) {
    if(x < 0 || y < 0 || x >= W || y >= H) {
        c->offscreen++;
        return;
    }
    if(c->color == ColorBlack) c->px[y][x] = 1;
    else if(c->color == ColorWhite) c->px[y][x] = 0;
    else c->px[y][x] ^= 1;
}

void canvas_clear(Canvas* c) {
    memset(c->px, 0, sizeof(c->px));
    c->color = ColorBlack;
    c->offscreen = 0;
}
void canvas_set_color(Canvas* c, Color color) {
    c->color = color;
}
void canvas_invert_color(Canvas* c) {
    c->color = c->color == ColorBlack ? ColorWhite : (c->color == ColorWhite ? ColorBlack : ColorXOR);
}
void canvas_set_font(Canvas* c, Font font) {
    c->font = PREVIEW_FONTS[font < FontTotalNumber ? font : FontSecondary];
}
size_t canvas_width(const Canvas* c) {
    (void)c;
    return W;
}
size_t canvas_height(const Canvas* c) {
    (void)c;
    return H;
}

/* ---- u8g2 font format ---- */
typedef struct {
    const uint8_t* p;
    uint8_t bit;
} Bits;

static unsigned ubits(Bits* b, unsigned cnt) {
    unsigned val = (unsigned)(*b->p) >> b->bit;
    unsigned end = b->bit + cnt;
    if(end >= 8) {
        unsigned s = 8u - b->bit;
        b->p++;
        val |= (unsigned)(*b->p) << s;
        end -= 8;
    }
    b->bit = (uint8_t)end;
    return val & ((1u << cnt) - 1u);
}
static int sbits(Bits* b, unsigned cnt) {
    return (int)ubits(b, cnt) - (1 << (cnt - 1));
}

static const uint8_t* glyph_data(const uint8_t* font, uint8_t enc) {
    const uint8_t* g = font + 23;
    if(enc >= 'a') g += (font[19] << 8) | font[20];
    else if(enc >= 'A') g += (font[17] << 8) | font[18];
    for(;;) {
        if(g[1] == 0) return NULL;
        if(g[0] == enc) return g + 2;
        g += g[1];
    }
}

typedef struct {
    unsigned w, h;
    int x, y, dx;
    Bits bits;
} Glyph;

static bool glyph_header(const uint8_t* font, uint8_t enc, Glyph* gl) {
    const uint8_t* d = glyph_data(font, enc);
    if(!d) return false;
    gl->bits.p = d;
    gl->bits.bit = 0;
    gl->w = ubits(&gl->bits, font[4]);
    gl->h = ubits(&gl->bits, font[5]);
    gl->x = sbits(&gl->bits, font[6]);
    gl->y = sbits(&gl->bits, font[7]);
    gl->dx = sbits(&gl->bits, font[8]);
    return true;
}

static int draw_glyph(Canvas* c, int32_t x0, int32_t y0, uint8_t enc) {
    const uint8_t* f = c->font;
    Glyph g;
    if(!glyph_header(f, enc, &g)) return 0;
    if(g.w > 0) {
        int32_t tx = x0 + g.x, ty = y0 - ((int32_t)g.h + g.y);
        unsigned px = 0, py = 0;
        for(;;) {
            unsigned a = ubits(&g.bits, f[2]);
            unsigned b = ubits(&g.bits, f[3]);
            do {
                for(int pass = 0; pass < 2; pass++) {
                    unsigned len = pass ? b : a;
                    while(len--) {
                        if(pass) pset(c, tx + (int32_t)px, ty + (int32_t)py);
                        if(++px >= g.w) {
                            px = 0;
                            py++;
                        }
                    }
                }
            } while(ubits(&g.bits, 1) != 0);
            if(py >= g.h) break;
        }
    }
    return g.dx;
}

uint16_t canvas_string_width(Canvas* c, const char* str) {
    int w = 0, dx = 0;
    Glyph last = {0};
    bool have = false;
    for(const uint8_t* s = (const uint8_t*)str; *s; s++) {
        Glyph g;
        if(!glyph_header(c->font, *s, &g)) continue;
        dx = g.dx;
        w += dx;
        last = g;
        have = true;
    }
    if(have && last.w != 0) w = w - dx + (int)last.w + last.x;
    return (uint16_t)(w < 0 ? 0 : w);
}

size_t canvas_current_font_height(const Canvas* c) {
    return (size_t)(int8_t)c->font[13] - (int8_t)c->font[14]; /* ascent_A - descent_g */
}

void canvas_draw_str(Canvas* c, int32_t x, int32_t y, const char* str) {
    for(const uint8_t* s = (const uint8_t*)str; *s; s++) x += draw_glyph(c, x, y, *s);
}

void canvas_draw_str_aligned(Canvas* c, int32_t x, int32_t y, Align h, Align v, const char* str) {
    if(h == AlignRight) x -= canvas_string_width(c, str);
    else if(h == AlignCenter) x -= canvas_string_width(c, str) / 2;
    int8_t ascent = (int8_t)c->font[13];
    if(v == AlignTop) y += ascent;
    else if(v == AlignCenter) y += ascent / 2;
    canvas_draw_str(c, x, y, str);
}

void canvas_draw_dot(Canvas* c, int32_t x, int32_t y) {
    pset(c, x, y);
}

void canvas_draw_line(Canvas* c, int32_t x1, int32_t y1, int32_t x2, int32_t y2) {
    int32_t dx = abs(x2 - x1), sx = x1 < x2 ? 1 : -1;
    int32_t dy = -abs(y2 - y1), sy = y1 < y2 ? 1 : -1;
    int32_t err = dx + dy;
    for(;;) {
        pset(c, x1, y1);
        if(x1 == x2 && y1 == y2) break;
        int32_t e2 = 2 * err;
        if(e2 >= dy) {
            err += dy;
            x1 += sx;
        }
        if(e2 <= dx) {
            err += dx;
            y1 += sy;
        }
    }
}

void canvas_draw_box(Canvas* c, int32_t x, int32_t y, size_t w, size_t h) {
    for(size_t j = 0; j < h; j++)
        for(size_t i = 0; i < w; i++) pset(c, x + (int32_t)i, y + (int32_t)j);
}

void canvas_draw_frame(Canvas* c, int32_t x, int32_t y, size_t w, size_t h) {
    if(!w || !h) return;
    canvas_draw_line(c, x, y, x + (int32_t)w - 1, y);
    canvas_draw_line(c, x, y + (int32_t)h - 1, x + (int32_t)w - 1, y + (int32_t)h - 1);
    if(h > 2) {
        canvas_draw_line(c, x, y + 1, x, y + (int32_t)h - 2);
        canvas_draw_line(c, x + (int32_t)w - 1, y + 1, x + (int32_t)w - 1, y + (int32_t)h - 2);
    }
}

/* rounded corners: quarter circles (midpoint), as u8g2_DrawRFrame */
static void corner(uint8_t m[H + 8][W + 8], int32_t x0, int32_t y0, int32_t r, int q) {
    int32_t f = 1 - r, ddx = 1, ddy = -2 * r, x = 0, y = r;
    for(;;) {
        int32_t pts[2][2] = {{x, y}, {y, x}};
        for(int k = 0; k < 2; k++) {
            int32_t px = q & 1 ? x0 + pts[k][0] : x0 - pts[k][0];
            int32_t py = q & 2 ? y0 + pts[k][1] : y0 - pts[k][1];
            if(px >= -4 && py >= -4 && px < W + 4 && py < H + 4) m[py + 4][px + 4] = 1;
        }
        if(x >= y) break;
        if(f >= 0) {
            y--;
            ddy += 2;
            f += ddy;
        }
        x++;
        ddx += 2;
        f += ddx;
    }
}

static void rshape(Canvas* c, int32_t x, int32_t y, size_t w, size_t h, size_t r, bool fill) {
    static uint8_t m[H + 8][W + 8];
    memset(m, 0, sizeof(m));
    int32_t R = (int32_t)r, X2 = x + (int32_t)w - 1, Y2 = y + (int32_t)h - 1;
    corner(m, x + R, y + R, R, 0);
    corner(m, X2 - R, y + R, R, 1);
    corner(m, x + R, Y2 - R, R, 2);
    corner(m, X2 - R, Y2 - R, R, 3);
    for(int32_t i = x + R; i <= X2 - R; i++) {
        if(i >= -4 && i < W + 4) {
            if(y >= -4 && y < H + 4) m[y + 4][i + 4] = 1;
            if(Y2 >= -4 && Y2 < H + 4) m[Y2 + 4][i + 4] = 1;
        }
    }
    for(int32_t j = y + R; j <= Y2 - R; j++) {
        if(j >= -4 && j < H + 4) {
            if(x >= -4 && x < W + 4) m[j + 4][x + 4] = 1;
            if(X2 >= -4 && X2 < W + 4) m[j + 4][X2 + 4] = 1;
        }
    }
    for(int32_t j = -4; j < H + 4; j++) {
        int32_t lo = W + 8, hi = -8;
        for(int32_t i = -4; i < W + 4; i++)
            if(m[j + 4][i + 4]) {
                if(i < lo) lo = i;
                if(i > hi) hi = i;
            }
        if(hi < lo) continue;
        for(int32_t i = lo; i <= hi; i++)
            if(fill || m[j + 4][i + 4]) pset(c, i, j);
    }
}

void canvas_draw_rframe(Canvas* c, int32_t x, int32_t y, size_t w, size_t h, size_t r) {
    rshape(c, x, y, w, h, r, false);
}
void canvas_draw_rbox(Canvas* c, int32_t x, int32_t y, size_t w, size_t h, size_t r) {
    rshape(c, x, y, w, h, r, true);
}

void canvas_draw_triangle(Canvas* c, int32_t x, int32_t y, size_t base, size_t height, CanvasDirection dir) {
    int32_t b = (int32_t)base / 2, hh = (int32_t)height - 1;
    if(dir == CanvasDirectionBottomToTop) {
        canvas_draw_line(c, x - b, y, x + b, y);
        canvas_draw_line(c, x - b, y, x, y - hh);
        canvas_draw_line(c, x, y - hh, x + b, y);
    } else if(dir == CanvasDirectionTopToBottom) {
        canvas_draw_line(c, x - b, y, x + b, y);
        canvas_draw_line(c, x - b, y, x, y + hh);
        canvas_draw_line(c, x, y + hh, x + b, y);
    } else if(dir == CanvasDirectionRightToLeft) {
        canvas_draw_line(c, x, y - b, x, y + b);
        canvas_draw_line(c, x, y - b, x - hh, y);
        canvas_draw_line(c, x - hh, y, x, y + b);
    } else {
        canvas_draw_line(c, x, y - b, x, y + b);
        canvas_draw_line(c, x, y - b, x + hh, y);
        canvas_draw_line(c, x + hh, y, x, y + b);
    }
}
