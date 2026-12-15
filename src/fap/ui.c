/*
 * WiFi RSSI Finder – drawing primitives. See ui.h.
 * SPDX-License-Identifier: MIT
 */
#include "ui.h"

#include <stdio.h>
#include <string.h>

#ifdef UI_HOST_PREVIEW
char ui_fit_log[512]; /* host preview: texts that had to be shortened */
#endif

bool ui_fit(Canvas* c, const char* in, int max_w, char* out, size_t out_size) {
#ifdef UI_HOST_PREVIEW
    if(canvas_string_width(c, in) > max_w && strlen(ui_fit_log) + strlen(in) + 4 < sizeof(ui_fit_log)) {
        strcat(ui_fit_log, "[");
        strcat(ui_fit_log, in);
        strcat(ui_fit_log, "] ");
    }
#endif
    snprintf(out, out_size, "%s", in);
    if(max_w <= 0) {
        out[0] = '\0';
        return in[0] != '\0';
    }
    if(canvas_string_width(c, out) <= max_w) return false;
    size_t n = strlen(out);
    while(n > 0) {
        n--;
        while(n > 0 && out[n - 1] == ' ') n--; /* no dangling space before the mark */
        if(n + sizeof(UI_ELLIPSIS) > out_size) continue;
        memcpy(out + n, UI_ELLIPSIS, sizeof(UI_ELLIPSIS));
        if(canvas_string_width(c, out) <= max_w) return true;
    }
    snprintf(out, out_size, "%s", canvas_string_width(c, UI_ELLIPSIS) <= max_w ? UI_ELLIPSIS : "");
    return true;
}

void ui_status_bar(Canvas* c, const char* title, const char* right) {
    canvas_set_color(c, ColorBlack);
    canvas_draw_box(c, 0, 0, UI_W, UI_STATUS_H);
    canvas_set_color(c, ColorWhite);
    canvas_set_font(c, FontSecondary);
    int right_w = 0;
    if(right && right[0]) {
        right_w = canvas_string_width(c, right) + 4;
        canvas_draw_str_aligned(c, UI_W - UI_MARGIN, UI_STATUS_BL, AlignRight, AlignBottom, right);
    }
    char t[40];
    ui_fit(c, title, UI_W - 2 * UI_MARGIN - right_w, t, sizeof(t));
    canvas_draw_str(c, UI_MARGIN, UI_STATUS_BL, t);
    canvas_set_color(c, ColorBlack);
}

void ui_status_activity(Canvas* c, int x, uint32_t now_ms) {
    /* three dots, one lit at a time: "something is running", no fake progress */
    canvas_set_color(c, ColorWhite);
    int on = (int)((now_ms / 250u) % 3u);
    for(int i = 0; i < 3; i++) {
        if(i == on) canvas_draw_box(c, x + i * 3, 4, 2, 2);
        else canvas_draw_dot(c, x + i * 3, 5);
    }
    canvas_set_color(c, ColorBlack);
}

/* key glyphs, 7 px high, drawn with the baseline at y */
static int key_glyph(Canvas* c, int x, int y, UiKey k) {
    switch(k) {
    case UiKeyOk:
        canvas_draw_rframe(c, x, y - 7, 13, 8, 2);
        canvas_draw_str(c, x + 2, y - 1, "OK");
        return 15;
    case UiKeyBack:
        /* return arrow */
        canvas_draw_line(c, x + 1, y - 4, x + 6, y - 4);
        canvas_draw_line(c, x + 6, y - 4, x + 6, y - 1);
        canvas_draw_line(c, x + 1, y - 4, x + 3, y - 6);
        canvas_draw_line(c, x + 1, y - 4, x + 3, y - 2);
        return 9;
    case UiKeyLeft:
        canvas_draw_triangle(c, x + 3, y - 4, 7, 4, CanvasDirectionRightToLeft);
        return 6;
    case UiKeyRight:
        canvas_draw_triangle(c, x + 1, y - 4, 7, 4, CanvasDirectionLeftToRight);
        return 6;
    case UiKeyUpDown:
        canvas_draw_triangle(c, x + 3, y - 5, 7, 3, CanvasDirectionBottomToTop);
        canvas_draw_triangle(c, x + 3, y - 3, 7, 3, CanvasDirectionTopToBottom);
        return 8;
    case UiKeyLeftRight:
        canvas_draw_triangle(c, x + 2, y - 4, 7, 3, CanvasDirectionRightToLeft);
        canvas_draw_triangle(c, x + 5, y - 4, 7, 3, CanvasDirectionLeftToRight);
        return 9;
    default:
        return 0;
    }
}

static int hint_width(Canvas* c, UiKey k, const char* t) {
    int kw = k == UiKeyOk ? 15 : (k == UiKeyBack ? 9 : (k == UiKeyUpDown ? 8 : (k == UiKeyLeftRight ? 9 : (k ? 6 : 0))));
    return kw + (t ? canvas_string_width(c, t) : 0);
}

void ui_hint_bar(Canvas* c, UiKey k1, const char* t1, UiKey k2, const char* t2) {
    canvas_set_color(c, ColorBlack);
    canvas_draw_line(c, 0, UI_HINT_LINE, UI_W - 1, UI_HINT_LINE);
    canvas_set_font(c, FontSecondary);
    if(k1 || t1) {
        int x = UI_MARGIN;
        x += key_glyph(c, x, UI_HINT_BL, k1);
        if(t1) canvas_draw_str(c, x, UI_HINT_BL, t1);
    }
    if(k2 || t2) {
        int x = UI_W - UI_MARGIN - hint_width(c, k2, t2);
        x += key_glyph(c, x, UI_HINT_BL, k2);
        if(t2) canvas_draw_str(c, x, UI_HINT_BL, t2);
    }
}

void ui_mark(Canvas* c, int x, int y, UiMark m) {
    switch(m) {
    case UiMarkFilled:
        canvas_draw_rbox(c, x, y, 5, 5, 1);
        break;
    case UiMarkHalf:
        canvas_draw_rframe(c, x, y, 5, 5, 1);
        canvas_draw_box(c, x + 1, y + 2, 3, 2);
        break;
    case UiMarkHollow:
        canvas_draw_rframe(c, x, y, 5, 5, 1);
        break;
    case UiMarkCross:
        canvas_draw_line(c, x, y, x + 4, y + 4);
        canvas_draw_line(c, x, y + 4, x + 4, y);
        break;
    default:
        break;
    }
}

void ui_list_row_mark(Canvas* c, int r, bool selected, UiMark mark, const char* left, const char* right) {
    ui_row(c, UI_TOP + r * UI_ROW_H, selected, mark, left, right);
}

void ui_row(Canvas* c, int y, bool selected, UiMark mark, const char* left, const char* right) {
    canvas_set_font(c, FontSecondary);
    canvas_set_color(c, ColorBlack);
    if(selected) canvas_draw_rframe(c, 0, y, UI_W - UI_SCROLL_W - 1, UI_ROW_H, 2);
    int x = UI_MARGIN + 1;
    if(mark != UiMarkNone) {
        ui_mark(c, x, y + 3, mark);
        x += 8;
    }
    int right_w = 0;
    if(right && right[0]) {
        right_w = canvas_string_width(c, right) + 4;
        canvas_draw_str_aligned(c, UI_TEXT_RIGHT - 1, y + UI_ROW_BL, AlignRight, AlignBottom, right);
    }
    char t[48];
    ui_fit(c, left ? left : "", UI_TEXT_RIGHT - 1 - x - right_w, t, sizeof(t));
    canvas_draw_str(c, x, y + UI_ROW_BL, t);
}

void ui_list_row(Canvas* c, int r, bool selected, const char* left, const char* right) {
    ui_list_row_mark(c, r, selected, UiMarkNone, left, right);
}

void ui_scrollbar(Canvas* c, uint16_t first, uint16_t visible, uint16_t total) {
    ui_scrollbar_at(c, UI_TOP, UI_LIST_ROWS * UI_ROW_H, first, visible, total);
}

void ui_scrollbar_at(Canvas* c, int y0, int h, uint16_t first, uint16_t visible, uint16_t total) {
    if(total <= visible || total == 0) return;
    const int x = UI_W - 2;
    for(int y = y0; y < y0 + h; y += 2) canvas_draw_dot(c, x, y);
    int th = h * visible / total;
    if(th < 4) th = 4;
    int ty = y0 + (h - th) * first / (total - visible);
    canvas_draw_box(c, x - 1, ty, 3, (size_t)th);
}

void ui_list_scroll(uint16_t sel, uint16_t count, uint16_t visible, uint16_t* top) {
    if(count <= visible) {
        *top = 0;
        return;
    }
    if(sel < *top) *top = sel;
    if(sel >= *top + visible) *top = (uint16_t)(sel - visible + 1);
    if(*top > count - visible) *top = (uint16_t)(count - visible);
}

static uint8_t level(int16_t dbm, uint8_t max) {
    if(dbm == INT16_MIN) return 0;
    int v = dbm < -95 ? -95 : (dbm > -35 ? -35 : dbm);
    return (uint8_t)((v + 95) * max / 60);
}

void ui_signal_bars(Canvas* c, int x, int yb, int16_t dbm, uint8_t bars, bool stale) {
    uint8_t lit = level(dbm, bars);
    for(uint8_t i = 0; i < bars; i++) {
        int h = 2 + i * 2;
        int bx = x + i * 3;
        if(i < lit && !stale) canvas_draw_box(c, bx, yb - h + 1, 2, (size_t)h);
        else if(i < lit) { /* stale: dotted */
            for(int y = yb - h + 1; y <= yb; y += 2) canvas_draw_dot(c, bx, y);
        } else canvas_draw_dot(c, bx, yb);
    }
}

void ui_meter(Canvas* c, int x, int y, int w, int h, int16_t dbm, int16_t peak) {
    canvas_draw_frame(c, x, y, (size_t)w, (size_t)h);
    for(int i = 1; i < 7; i++) canvas_draw_dot(c, x + i * (w - 1) / 7, y + h); /* scale ticks every 10 dB */
    uint8_t fill = level(dbm, (uint8_t)(w - 4));
    if(fill) canvas_draw_box(c, x + 2, y + 2, fill, (size_t)(h - 4));
    if(peak != INT16_MIN) {
        int px = x + 2 + level(peak, (uint8_t)(w - 4));
        if(px > x + w - 2) px = x + w - 2;
        canvas_draw_line(c, px, y - 2, px, y + h + 1);
    }
}

void ui_detail_row(Canvas* c, int y, const char* label, const char* value) {
    canvas_set_font(c, FontSecondary);
    canvas_draw_str(c, UI_MARGIN, y, label);
    int lw = canvas_string_width(c, label) + 6;
    char v[48];
    ui_fit(c, value, UI_TEXT_RIGHT - UI_MARGIN - lw, v, sizeof(v));
    canvas_draw_str_aligned(c, UI_TEXT_RIGHT, y, AlignRight, AlignBottom, v);
}

void ui_message(Canvas* c, const char* l1, const char* l2, const char* l3) {
    const char* l[3] = {l1, l2, l3};
    int n = 0;
    for(int i = 0; i < 3; i++)
        if(l[i]) n++;
    int y = UI_TOP + (UI_HINT_LINE - UI_TOP - n * 11) / 2 + 9;
    for(int i = 0; i < 3; i++) {
        if(!l[i]) continue;
        canvas_set_font(c, i == 0 ? FontPrimary : FontSecondary);
        char t[48];
        ui_fit(c, l[i], UI_W - 2 * UI_MARGIN, t, sizeof(t));
        canvas_draw_str_aligned(c, UI_W / 2, y, AlignCenter, AlignBottom, t);
        y += 11;
    }
}

void ui_dialog(Canvas* c, const char* title, const char* l1, const char* l2, const char* l3, const char* ok_text) {
    const int x = 6, y = 6, w = UI_W - 12, h = UI_H - 12;
    canvas_set_color(c, ColorWhite);
    canvas_draw_box(c, x - 1, y - 1, (size_t)w + 2, (size_t)h + 2);
    canvas_set_color(c, ColorBlack);
    canvas_draw_rframe(c, x, y, (size_t)w, (size_t)h, 3);
    canvas_draw_box(c, x, y, (size_t)w, 11);
    canvas_draw_rframe(c, x, y, (size_t)w, (size_t)h, 3);
    canvas_set_color(c, ColorWhite);
    canvas_set_font(c, FontSecondary);
    char t[40];
    ui_fit(c, title, w - 8, t, sizeof(t));
    canvas_draw_str(c, x + 4, y + 9, t);
    canvas_set_color(c, ColorBlack);
    const char* l[3] = {l1, l2, l3};
    for(int i = 0; i < 3; i++) {
        if(!l[i]) continue;
        ui_fit(c, l[i], w - 8, t, sizeof(t));
        canvas_draw_str(c, x + 4, y + 21 + i * 9, t);
    }
    if(ok_text) {
        int tw = canvas_string_width(c, ok_text) + 17;
        int bx = x + w - tw - 4;
        key_glyph(c, bx, y + h - 3, UiKeyOk);
        canvas_draw_str(c, bx + 15, y + h - 3, ok_text);
    }
}

int ui_tag(Canvas* c, int x, int yb, const char* text) {
    canvas_set_font(c, FontSecondary);
    int w = canvas_string_width(c, text) + 4;
    canvas_draw_rbox(c, x, yb - 8, (size_t)w, 9, 1);
    canvas_set_color(c, ColorWhite);
    canvas_draw_str(c, x + 2, yb - 1, text);
    canvas_set_color(c, ColorBlack);
    return w;
}
