/*
 * WiFi RSSI Finder – drawing primitives for a consistent 128x64 layout.
 *
 * Visual language (docs/UI.md): the Flipper Zero's own monochrome LCD with its amber backlight,
 * built-in fonts only, an inverted status bar, thin separator lines, a rounded selection frame
 * and a key hint bar. All sizes live here, all views use these renderers.
 * Renderers only draw: no UART, no radio, no blocking calls.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#ifdef UI_HOST_PREVIEW
#include "tests/host_canvas.h"
#else
#include <gui/canvas.h>
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- grid ---- */
#define UI_W          128
#define UI_H          64
#define UI_MARGIN     2 /* left/right text inset */
#define UI_STATUS_H   10 /* inverted bar, rows 0..9 */
#define UI_STATUS_BL  8 /* status text baseline */
#define UI_TOP        11 /* first content row */
#define UI_ROW_H      10 /* list row pitch */
#define UI_ROW_BL     8 /* text baseline inside a row */
#define UI_LIST_ROWS  4 /* rows between status bar and hint bar */
#define UI_HINT_LINE  53 /* separator above the hint bar */
#define UI_HINT_BL    62 /* hint text baseline */
#define UI_SCROLL_W   3 /* scrollbar column at the right edge */
#define UI_TEXT_RIGHT (UI_W - UI_MARGIN - UI_SCROLL_W) /* right edge for text in lists */
#define UI_ELLIPSIS   ".." /* truncation mark (the built-in fonts have no ellipsis glyph) */

typedef enum {
    UiKeyNone = 0,
    UiKeyOk,
    UiKeyBack,
    UiKeyLeft,
    UiKeyRight,
    UiKeyUpDown,
    UiKeyLeftRight,
} UiKey;

/* Fit text into max_w pixels with the current font: unchanged if it fits, otherwise cut at the
 * end and marked with "..". Returns true if it was shortened. out must hold the input + 3 bytes. */
bool ui_fit(Canvas* c, const char* in, int max_w, char* out, size_t out_size);

/* Inverted status bar: title left (shortened if needed), optional right text. */
void ui_status_bar(Canvas* c, const char* title, const char* right);
/* Small activity indicator inside the status bar (left of the right text), driven by time. */
void ui_status_activity(Canvas* c, int x, uint32_t now_ms);

/* Hint bar at the bottom: up to two key hints, left-aligned and right-aligned. */
void ui_hint_bar(Canvas* c, UiKey k1, const char* t1, UiKey k2, const char* t2);

/* List row r (0..UI_LIST_ROWS-1). Left text is fitted to the space the right text leaves. */
void ui_list_row(Canvas* c, int r, bool selected, const char* left, const char* right);
/* Same, with a 5x5 status mark before the left text (see UiMark). */
typedef enum {
    UiMarkNone = 0,
    UiMarkFilled, /* strong evidence */
    UiMarkHalf, /* partial evidence */
    UiMarkHollow, /* weak / uncertain */
    UiMarkCross, /* ended / left */
} UiMark;
void ui_list_row_mark(Canvas* c, int r, bool selected, UiMark mark, const char* left, const char* right);
/* Row with its top at pixel y (for lists below a sub header). */
void ui_row(Canvas* c, int y, bool selected, UiMark mark, const char* left, const char* right);
void ui_mark(Canvas* c, int x, int y_top, UiMark m);

/* Vertical scrollbar in the list area (hidden if everything fits). */
void ui_scrollbar(Canvas* c, uint16_t first, uint16_t visible, uint16_t total);
void ui_scrollbar_at(Canvas* c, int y0, int h, uint16_t first, uint16_t visible, uint16_t total);
/* Keep sel visible; updates *top. */
void ui_list_scroll(uint16_t sel, uint16_t count, uint16_t visible, uint16_t* top);

/* Signal bars, bottom aligned at (x, y_bottom). dbm == INT16_MIN draws empty outlines. */
void ui_signal_bars(Canvas* c, int x, int y_bottom, int16_t dbm, uint8_t bars, bool stale);
/* Horizontal level meter from -100 to -30 dBm with an optional peak tick. */
void ui_meter(Canvas* c, int x, int y, int w, int h, int16_t dbm, int16_t peak);

/* Detail row at text baseline y: label left, value right (value fitted). */
void ui_detail_row(Canvas* c, int y, const char* label, const char* value);

/* Centered message for empty / error states, up to three lines. */
void ui_message(Canvas* c, const char* l1, const char* l2, const char* l3);

/* Modal dialog box over the current view: title, up to three text lines, primary key hint. */
void ui_dialog(Canvas* c, const char* title, const char* l1, const char* l2, const char* l3, const char* ok_text);

/* Small inverted tag, e.g. "ALT" for stale values. Returns its width. */
int ui_tag(Canvas* c, int x, int y_baseline, const char* text);
