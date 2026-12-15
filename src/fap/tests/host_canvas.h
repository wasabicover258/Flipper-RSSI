/*
 * Host stand-in for the subset of the Flipper canvas API (gui/canvas.h, SDK API 88.2) that the
 * FAP views use. Renders into a 128x64 1-bit buffer with the firmware's own u8g2 fonts
 * (extracted from the local ufbt SDK by tools/ui_preview/extract_fonts.py).
 * Host preview and layout tests only; never part of the FAP.
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    ColorWhite = 0x00,
    ColorBlack = 0x01,
    ColorXOR = 0x02,
} Color;

typedef enum {
    FontPrimary,
    FontSecondary,
    FontKeyboard,
    FontBigNumbers,
    FontTotalNumber,
} Font;

typedef enum {
    AlignLeft,
    AlignRight,
    AlignTop,
    AlignBottom,
    AlignCenter,
} Align;

typedef enum {
    CanvasDirectionLeftToRight,
    CanvasDirectionTopToBottom,
    CanvasDirectionRightToLeft,
    CanvasDirectionBottomToTop,
} CanvasDirection;

typedef struct Canvas Canvas;

void canvas_clear(Canvas* c);
void canvas_set_color(Canvas* c, Color color);
void canvas_invert_color(Canvas* c);
void canvas_set_font(Canvas* c, Font font);
size_t canvas_width(const Canvas* c);
size_t canvas_height(const Canvas* c);
size_t canvas_current_font_height(const Canvas* c);
uint16_t canvas_string_width(Canvas* c, const char* str);
void canvas_draw_str(Canvas* c, int32_t x, int32_t y, const char* str);
void canvas_draw_str_aligned(Canvas* c, int32_t x, int32_t y, Align h, Align v, const char* str);
void canvas_draw_dot(Canvas* c, int32_t x, int32_t y);
void canvas_draw_line(Canvas* c, int32_t x1, int32_t y1, int32_t x2, int32_t y2);
void canvas_draw_box(Canvas* c, int32_t x, int32_t y, size_t w, size_t h);
void canvas_draw_frame(Canvas* c, int32_t x, int32_t y, size_t w, size_t h);
void canvas_draw_rframe(Canvas* c, int32_t x, int32_t y, size_t w, size_t h, size_t r);
void canvas_draw_rbox(Canvas* c, int32_t x, int32_t y, size_t w, size_t h, size_t r);
void canvas_draw_triangle(Canvas* c, int32_t x, int32_t y, size_t base, size_t height, CanvasDirection dir);

/* ---- host only ---- */
Canvas* host_canvas_alloc(void);
void host_canvas_free(Canvas* c);
bool host_canvas_pixel(const Canvas* c, int x, int y);
/* pixels the view tried to draw outside 128x64 since the last clear (layout test) */
uint32_t host_canvas_offscreen(const Canvas* c);
/* widest string drawn since the last clear that ran past the right screen edge (0 = none) */
void host_canvas_write_pbm(const Canvas* c, const char* path);
