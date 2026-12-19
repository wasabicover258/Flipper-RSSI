/*
 * WiFi RSSI Finder – screen renderers. See views.h and docs/UI.md.
 * Texts are ASCII only: the built-in Flipper fonts have no accented characters.
 * SPDX-License-Identifier: MIT
 */
#include "views.h"

#include "beep.h"

#include <stdio.h>
#include <string.h>

#define STA_SUB_BL   19 /* baseline of the sub header line in the station list */
#define STA_LIST_Y   21 /* first station row */
#define STA_ROWS     3
#define DETAIL_BL0   20 /* first detail row baseline */
#define DETAIL_PITCH 9

/* ---------------- helpers ---------------- */

void view_ssid(const WrfAp* ap, char* out, size_t size) {
    snprintf(out, size, "%s", ap->hidden || !ap->ssid[0] ? "<hidden>" : ap->ssid);
}

void view_age(uint32_t ms, char* out, size_t size) {
    uint32_t s = ms / 1000u;
    if(s < 100) snprintf(out, size, "%lus", (unsigned long)s);
    else if(s < 6000) snprintf(out, size, "%lumin", (unsigned long)(s / 60u));
    else snprintf(out, size, "%luh", (unsigned long)(s / 3600u));
}

void view_board_label(const UiCtx* x, char* out, size_t size) {
    const Session* s = x->s;
    if(x->ui->uart_unavailable) snprintf(out, size, "USART busy");
    else if(s->state == SessionProbing) snprintf(out, size, "probing");
    else if(!s->have_ident) snprintf(out, size, "no IDENT");
    else snprintf(out, size, "%.6s %.8s", s->ident.brand, s->ident.fw);
}

void view_station_title(const uint8_t mac[6], char* out, size_t size) {
    snprintf(out, size, "STA %02X:%02X:%02X", mac[3], mac[4], mac[5]);
}

static const char* band(uint16_t ch) {
    return wrf_channel_is_5ghz(ch) ? "5G" : "2G";
}

static const char* sort_name(ApSort s) {
    return s == ApSortSsid ? "A-Z" : (s == ApSortChannel ? "Channel" : "Signal");
}

static UiMark sta_mark(StaAssoc a) {
    switch(a) {
    case StaAssocLikely:
        return UiMarkFilled;
    case StaAssocJoin:
        return UiMarkHalf;
    case StaAssocLeft:
        return UiMarkCross;
    default:
        return UiMarkHollow;
    }
}

static bool sta_visible(const UiCtx* x, const StaInfo* e) {
    return !x->ui->sta_only_likely || sta_assess(e) == StaAssocLikely;
}

uint16_t view_sta_visible(const UiCtx* x) {
    uint16_t n = 0;
    for(uint16_t i = 0; i < x->s->sta.count; i++)
        if(sta_visible(x, &x->s->sta.e[i])) n++;
    return n;
}

int view_sta_index(const UiCtx* x, uint16_t row) {
    uint16_t n = 0;
    for(uint16_t i = 0; i < x->s->sta.count; i++) {
        if(!sta_visible(x, &x->s->sta.e[i])) continue;
        if(n == row) return (int)i;
        n++;
    }
    return -1;
}

int view_detail_index(const UiCtx* x) {
    return ap_table_find(&x->s->table, x->ui->detail_bssid);
}

static void no_uart(Canvas* c) {
    ui_message(c, "USART busy", "Close the other GPIO app,", "then start this app again.");
}

/* ---------------- menu ---------------- */

void view_menu(Canvas* c, const UiCtx* x) {
    char board[24], right[16];
    view_board_label(x, board, sizeof(board));
    ui_status_bar(c, "WiFi RSSI Finder", board);
    UiState* ui = x->ui;
    static const char* const items[MenuCount] = {
        "Scan WiFi", "Networks / Search", "Channel map", "Board info", "Settings", "Help"};
    ui_list_scroll(ui->menu_sel, MenuCount, UI_LIST_ROWS, &ui->menu_top);
    for(int r = 0; r < UI_LIST_ROWS; r++) {
        uint16_t i = ui->menu_top + r;
        if(i >= MenuCount) break;
        right[0] = '\0';
        if(i == MenuList && x->s->table.count) snprintf(right, sizeof(right), "%u", x->s->table.count);
        ui_list_row(c, r, i == ui->menu_sel, items[i], right);
    }
    ui_scrollbar(c, ui->menu_top, UI_LIST_ROWS, MenuCount);
    ui_hint_bar(c, UiKeyOk, "Open", UiKeyBack, "Exit");
}

/* ---------------- scan ---------------- */

void view_scan(Canvas* c, const UiCtx* x) {
    const Session* s = x->s;
    ui_status_bar(c, "WiFi scan", "2.4+5 GHz");
    if(x->ui->uart_unavailable) {
        no_uart(c);
        ui_hint_bar(c, UiKeyBack, "Back", UiKeyNone, NULL);
        return;
    }
    if(s->state == SessionError) {
        ui_message(c, "Scan failed", s->error, NULL);
        ui_hint_bar(c, UiKeyOk, "Retry", UiKeyBack, "Back");
        return;
    }
    ui_status_activity(c, 50, x->now);
    uint32_t el = x->now - x->ui->scan_started;
    uint32_t expect = (s->cfg.scan_three_rounds ? 3u : 1u) * 11000u; /* 38 channels x 280 ms dwell */
    canvas_set_font(c, FontSecondary);
    canvas_draw_str(c, UI_MARGIN, 21, "Listening on all channels");
    /* time bar: elapsed against the typical sweep time, not a progress claim */
    int w = UI_W - 2 * UI_MARGIN;
    canvas_draw_frame(c, UI_MARGIN, 25, (size_t)w, 7);
    uint32_t fill = el >= expect ? (uint32_t)(w - 4) : el * (uint32_t)(w - 4) / expect;
    if(fill) canvas_draw_box(c, UI_MARGIN + 2, 27, fill, 3);
    char b[40];
    snprintf(b, sizeof(b), "%lus of approx. %lus", (unsigned long)(el / 1000u), (unsigned long)(expect / 1000u));
    canvas_draw_str(c, UI_MARGIN, 41, b);
    char board[24];
    view_board_label(x, board, sizeof(board));
    snprintf(b, sizeof(b), "Board: %s", board);
    ui_detail_row(c, 50, b, "");
    ui_hint_bar(c, UiKeyBack, "Cancel", UiKeyNone, NULL);
}

/* ---------------- AP list ---------------- */

void view_ap_list(Canvas* c, const UiCtx* x) {
    const Session* s = x->s;
    UiState* ui = x->ui;
    const ApTable* t = &s->table;
    char hdr[24];
    snprintf(hdr, sizeof(hdr), "%u | %s", t->count, sort_name(ui->sort));
    ui_status_bar(c, s->state == SessionStopping ? "Networks (wait)" : "Networks", hdr);
    if(s->state == SessionStopping) ui_status_activity(c, 58, x->now);
    if(t->count == 0) {
        ui_message(c, "No networks", "No scan yet or nothing", "received.");
        ui_hint_bar(c, UiKeyOk, "Scan", UiKeyBack, "Menu");
        return;
    }
    /* keep the cursor on the same BSSID across re-sorting and new scans */
    if(ui->sel_valid) {
        int i = ap_table_find(t, ui->sel_bssid);
        if(i >= 0) ui->list_sel = (uint16_t)i;
    }
    if(ui->list_sel >= t->count) ui->list_sel = t->count - 1;
    memcpy(ui->sel_bssid, t->e[ui->list_sel].ap.bssid, 6);
    ui->sel_valid = true;
    ui_list_scroll(ui->list_sel, t->count, UI_LIST_ROWS, &ui->list_top);
    for(int r = 0; r < UI_LIST_ROWS; r++) {
        uint16_t i = ui->list_top + r;
        if(i >= t->count) break;
        const WrfAp* ap = &t->e[i].ap;
        char name[WRF_SSID_BUF + 12], right[16];
        view_ssid(ap, name, sizeof(name));
        if(ap->rssi == WRF_RSSI_INVALID) snprintf(right, sizeof(right), "%s %u --", band(ap->channel), ap->channel);
        else snprintf(right, sizeof(right), "%s %u %d", band(ap->channel), ap->channel, ap->rssi);
        ui_list_row(c, r, i == ui->list_sel, name, right);
    }
    ui_scrollbar(c, ui->list_top, UI_LIST_ROWS, t->count);
    ui_hint_bar(c, UiKeyOk, "Details", UiKeyLeftRight, "Sort");
}

/* ---------------- AP details ---------------- */

void view_ap_detail(Canvas* c, const UiCtx* x) {
    const Session* s = x->s;
    int i = view_detail_index(x);
    if(i < 0) {
        ui_status_bar(c, "Details", NULL);
        ui_message(c, "Network no longer", "in the list.", NULL);
        ui_hint_bar(c, UiKeyBack, "Back", UiKeyNone, NULL);
        return;
    }
    const WrfAp* ap = &s->table.e[i].ap;
    char name[WRF_SSID_BUF + 12], b[32], right[16];
    view_ssid(ap, name, sizeof(name));
    if(ap->rssi == WRF_RSSI_INVALID) snprintf(right, sizeof(right), "-- dBm");
    else snprintf(right, sizeof(right), "%d dBm", ap->rssi);
    ui_status_bar(c, name, right);

    char mac[18];
    wrf_format_mac(ap->bssid, mac);
    ui_detail_row(c, DETAIL_BL0, "BSSID", mac);
    snprintf(b, sizeof(b), "%u (%s)", ap->channel, wrf_channel_is_5ghz(ap->channel) ? "5 GHz" : "2.4 GHz");
    ui_detail_row(c, DETAIL_BL0 + DETAIL_PITCH, "Channel", b);
    const char* pmf = ap->pmf >= 2 ? " PMF req." : (ap->pmf == 1 ? " PMF opt." : "");
    snprintf(b, sizeof(b), "%s%s", wrf_security_label(ap->security), pmf);
    ui_detail_row(c, DETAIL_BL0 + 2 * DETAIL_PITCH, "Security", b);
    bool sta_ok = session_sta_available(s);
    if(!sta_ok) {
        ui_detail_row(c, DETAIL_BL0 + 3 * DETAIL_PITCH, "Stations", "needs FW 0.2");
    } else if(s->sta_valid && memcmp(s->sta_bssid, ap->bssid, 6) == 0 && s->sta_have_status) {
        snprintf(b, sizeof(b), "%u seen", s->sta.count);
        ui_detail_row(c, DETAIL_BL0 + 3 * DETAIL_PITCH, "Stations", b);
    } else {
        ui_detail_row(c, DETAIL_BL0 + 3 * DETAIL_PITCH, "Stations", "not scanned");
    }
    ui_hint_bar(c, UiKeyOk, "Search", sta_ok ? UiKeyRight : UiKeyNone, sta_ok ? "Stations" : NULL);
}

/* ---------------- RSSI search ---------------- */

static void draw_trend(Canvas* c, int x, int y, RssiTrend tr) {
    switch(tr) {
    case RssiTrendUp:
        canvas_draw_triangle(c, x, y + 2, 9, 5, CanvasDirectionBottomToTop);
        canvas_draw_triangle(c, x, y + 1, 5, 3, CanvasDirectionBottomToTop);
        break;
    case RssiTrendDown:
        canvas_draw_triangle(c, x, y - 2, 9, 5, CanvasDirectionTopToBottom);
        canvas_draw_triangle(c, x, y - 1, 5, 3, CanvasDirectionTopToBottom);
        break;
    case RssiTrendFlat:
        canvas_draw_box(c, x - 4, y - 1, 9, 2);
        break;
    default:
        break;
    }
}

static const char* trend_word(RssiTrend tr) {
    switch(tr) {
    case RssiTrendUp:
        return "stronger";
    case RssiTrendDown:
        return "weaker";
    case RssiTrendFlat:
        return "steady";
    default:
        return "trend ?";
    }
}

static void track_title(const UiCtx* x, char* out, size_t size) {
    if(x->s->target_is_station) view_station_title(x->s->target, out, size);
    else snprintf(out, size, "%s", x->ui->target_ssid);
}

static void track_graph(Canvas* c, const UiCtx* x) {
    const RssiFilter* f = &x->s->filter;
    char b[24];
    if(f->smoothed == RSSI_NONE) snprintf(b, sizeof(b), "-- dBm");
    else snprintf(b, sizeof(b), "%d dBm", f->smoothed);
    ui_status_bar(c, x->s->target_is_station ? "History STA" : "History", b);
    const int x0 = 20, yt = 12, h = 40, lo = -100, hi = -30;
    canvas_set_font(c, FontSecondary);
    canvas_draw_str(c, 0, yt + 6, "-30");
    canvas_draw_str(c, 0, yt + h, "-100");
    canvas_draw_line(c, x0 - 1, yt, x0 - 1, yt + h - 1);
    for(int gx = x0; gx < UI_W; gx += 3) canvas_draw_dot(c, gx, yt + h / 2);
    uint16_t n = f->hist_count, w = UI_W - x0;
    uint16_t start = n > w ? n - w : 0;
    int px = -1, py = -1;
    for(uint16_t i = start; i < n; i++) {
        RssiSample smp;
        int16_t sm;
        rssi_filter_history_at(f, i, &smp, &sm);
        int gx = x0 + (i - start);
        if(smp.raw == RSSI_NONE) {
            canvas_draw_dot(c, gx, yt + h - 1); /* miss marker on the baseline */
            px = -1;
            continue;
        }
        int v = sm == RSSI_NONE ? smp.raw : sm;
        v = v < lo ? lo : (v > hi ? hi : v);
        int gy = yt + h - 1 - (v - lo) * (h - 1) / (hi - lo);
        if(px >= 0) canvas_draw_line(c, px, py, gx, gy);
        else canvas_draw_dot(c, gx, gy);
        px = gx;
        py = gy;
    }
    ui_hint_bar(c, UiKeyUpDown, "Value", UiKeyNone, ". = not seen");
}

void view_track(Canvas* c, const UiCtx* x) {
    const Session* s = x->s;
    if(x->ui->track_graph && s->state != SessionError) {
        track_graph(c, x);
        return;
    }
    const RssiFilter* f = &s->filter;
    char title[WRF_SSID_BUF + 8], mode[24];
    track_title(x, title, sizeof(title));
    const char* rate = s->mode == TrackModeFast ? "2/s" : (s->mode == TrackModeRadar ? "10/s" : "1/11s");
    snprintf(mode, sizeof(mode), "ch%u %s", s->target_channel, rate);
    ui_status_bar(c, title, mode);
    if(s->state == SessionError) {
        ui_message(c, "No measurement", s->error, NULL);
        ui_hint_bar(c, UiKeyBack, "Back", UiKeyNone, NULL);
        return;
    }
    char b[32];
    uint32_t age = rssi_filter_age_ms(f, x->now);
    bool stale = age == UINT32_MAX || !beep_value_usable(age, s->target_is_station);

    /* big value */
    canvas_set_font(c, FontBigNumbers);
    if(f->smoothed == RSSI_NONE) snprintf(b, sizeof(b), "--");
    else snprintf(b, sizeof(b), "%d", f->smoothed);
    canvas_draw_str(c, UI_MARGIN, 32, b);
    int bw = canvas_string_width(c, b);
    canvas_set_font(c, FontSecondary);
    canvas_draw_str(c, UI_MARGIN + bw + 2, 32, "dBm");
    if(stale && f->smoothed != RSSI_NONE) ui_tag(c, UI_MARGIN + bw + 2, 23, "OLD");

    /* right column: trend and peak */
    draw_trend(c, UI_W - 8, 17, f->trend);
    canvas_draw_str_aligned(c, UI_W - 15, 21, AlignRight, AlignBottom, trend_word(f->trend));
    if(f->peak == RSSI_NONE) snprintf(b, sizeof(b), "Peak --");
    else snprintf(b, sizeof(b), "Peak %d", f->peak);
    canvas_draw_str_aligned(c, UI_W - UI_MARGIN, 31, AlignRight, AlignBottom, b);

    ui_meter(c, UI_MARGIN, 36, UI_W - 2 * UI_MARGIN, 6, stale ? INT16_MIN : f->smoothed, f->peak);

    char mac[18];
    wrf_format_mac(s->target, mac);
    if(age == UINT32_MAX) snprintf(b, sizeof(b), s->target_is_station ? "waiting" : "no value");
    else {
        char a[12];
        view_age(age, a, sizeof(a));
        snprintf(b, sizeof(b), "%s ago", a);
    }
    canvas_draw_str(c, UI_MARGIN, 51, mac);
    canvas_draw_str_aligned(c, UI_W - UI_MARGIN, 51, AlignRight, AlignBottom, b);
    ui_hint_bar(c, UiKeyOk, x->ui->csv_active ? "Peak 0 CSV" : "Peak 0", UiKeyLeftRight,
                x->ui->sound ? "Sound on" : "Sound off");
}

/* ---------------- stations ---------------- */

static void sta_subheader(Canvas* c, const UiCtx* x) {
    const Session* s = x->s;
    char b[40], a[12];
    canvas_set_font(c, FontSecondary);
    switch(s->sta_run) {
    case StaRunWaiting:
        snprintf(b, sizeof(b), "starting, channel %u", s->sta_channel);
        break;
    case StaRunNoResponse:
        ui_tag(c, UI_MARGIN, STA_SUB_BL, "NO RESPONSE");
        canvas_draw_str_aligned(c, UI_W - UI_MARGIN, STA_SUB_BL, AlignRight, AlignBottom, "Board?");
        return;
    case StaRunEnded:
        if(s->sta_stock)
            snprintf(b, sizeof(b), "scan complete (%u)", s->sta.count);
        else
            snprintf(b, sizeof(b), "ended by the board");
        break;
    case StaRunRejected:
        snprintf(b, sizeof(b), "rejected: %.20s", s->last_fw_error);
        break;
    default:
        view_age(s->sta_status.elapsed_ms, a, sizeof(a));
        snprintf(b, sizeof(b), "Ch %u | %s | %lu fr", s->sta_channel, a, (unsigned long)s->sta_status.frames_bss);
        break;
    }
    char t[40];
    bool full = s->sta_status.full_drops > 0 || s->sta.dropped > 0;
    int tw = 0;
    if(full) {
        tw = canvas_string_width(c, "FULL") + 4;
        ui_tag(c, UI_W - UI_MARGIN - tw, STA_SUB_BL, "FULL");
        tw += 3;
    }
    ui_fit(c, b, UI_W - 2 * UI_MARGIN - tw, t, sizeof(t));
    canvas_draw_str(c, UI_MARGIN, STA_SUB_BL, t);
}

void view_stations(Canvas* c, const UiCtx* x) {
    const Session* s = x->s;
    UiState* ui = x->ui;
    uint16_t vis = view_sta_visible(x);
    char right[32], title[40];
    if(ui->sta_only_likely) snprintf(right, sizeof(right), "%u/%u assoc.", vis, s->sta.count);
    else snprintf(right, sizeof(right), "%u seen", s->sta.count);
    snprintf(title, sizeof(title), "%s", ui->sta_ssid);
    ui_status_bar(c, title, right);
    sta_subheader(c, x);
    canvas_draw_line(c, 0, STA_SUB_BL + 1, UI_W - 1, STA_SUB_BL + 1);

    if(vis == 0) {
        canvas_set_font(c, FontSecondary);
        if(s->sta.count && ui->sta_only_likely) {
            canvas_draw_str_aligned(c, UI_W / 2, 34, AlignCenter, AlignBottom, "None with data traffic.");
            canvas_draw_str_aligned(c, UI_W / 2, 44, AlignCenter, AlignBottom, "Filter: Left/Right");
        } else if(s->sta_run == StaRunActive || s->sta_run == StaRunWaiting) {
            canvas_draw_str_aligned(c, UI_W / 2, 34, AlignCenter, AlignBottom, "No stations seen yet.");
            canvas_draw_str_aligned(c, UI_W / 2, 44, AlignCenter, AlignBottom, "Devices often send rarely.");
        } else {
            canvas_draw_str_aligned(c, UI_W / 2, 39, AlignCenter, AlignBottom, "No stations.");
        }
        ui_hint_bar(c, UiKeyBack, "Stop", UiKeyLeftRight, ui->sta_only_likely ? "All" : "Filter");
        return;
    }
    /* keep the cursor on the same MAC while rows are added */
    if(ui->sta_sel_valid) {
        for(uint16_t r = 0; r < vis; r++) {
            int i = view_sta_index(x, r);
            if(i >= 0 && memcmp(s->sta.e[i].mac, ui->sta_sel_mac, 6) == 0) {
                ui->sta_sel = r;
                break;
            }
        }
    }
    if(ui->sta_sel >= vis) ui->sta_sel = vis - 1;
    int si = view_sta_index(x, ui->sta_sel);
    if(si >= 0) {
        memcpy(ui->sta_sel_mac, s->sta.e[si].mac, 6);
        ui->sta_sel_valid = true;
    }
    ui_list_scroll(ui->sta_sel, vis, STA_ROWS, &ui->sta_top);
    for(int r = 0; r < STA_ROWS; r++) {
        uint16_t row = ui->sta_top + r;
        if(row >= vis) break;
        const StaInfo* e = &s->sta.e[view_sta_index(x, row)];
        char mac[18], a[12];
        wrf_format_mac(e->mac, mac);
        view_age(x->now - e->last_ms, a, sizeof(a));
        if(sta_rssi_fresh(e, x->now)) snprintf(right, sizeof(right), "%d %s", e->rssi, a);
        else snprintf(right, sizeof(right), "-- %s", a);
        ui_row(c, STA_LIST_Y + r * UI_ROW_H, row == ui->sta_sel, sta_mark(sta_assess(e)), mac, right);
    }
    ui_scrollbar_at(c, STA_LIST_Y, STA_ROWS * UI_ROW_H, ui->sta_top, STA_ROWS, vis);
    ui_hint_bar(c, UiKeyOk, "Details", UiKeyLeftRight, ui->sta_only_likely ? "All" : "Filter");
}

/* ---------------- station details ---------------- */

static void sta_detail_line(const UiCtx* x, const StaInfo* e, int line, const char** label, char* v, size_t vs) {
    char a[12];
    switch(line) {
    case 0:
        *label = "Status";
        snprintf(v, vs, "%s", sta_assoc_short(sta_assess(e)));
        break;
    case 1:
        *label = "Link";
        snprintf(v, vs, "unknown (passive)");
        break;
    case 2:
        *label = "Last seen";
        view_age(x->now - e->last_ms, a, sizeof(a));
        snprintf(v, vs, "%s ago", a);
        break;
    case 3:
        *label = "First seen";
        view_age(x->now - e->first_ms, a, sizeof(a));
        snprintf(v, vs, "%s ago", a);
        break;
    case 4:
        *label = "RSSI";
        if(e->rssi == WRF_RSSI_INVALID) snprintf(v, vs, "not available");
        else {
            view_age(x->now - e->rssi_ms, a, sizeof(a));
            snprintf(v, vs, "%s%d dBm (%s ago)", sta_rssi_fresh(e, x->now) ? "" : "old: ", e->rssi, a);
        }
        break;
    case 5:
        *label = "Frames";
        snprintf(v, vs, "%lu", (unsigned long)e->frames);
        break;
    case 6: {
        char fl[7];
        sta_flags_string(e->flags, fl);
        *label = "Evidence";
        snprintf(v, vs, "%s", fl);
        break;
    }
    case 7:
        *label = "Channel";
        snprintf(v, vs, "%u (same as AP)", x->s->sta_channel);
        break;
    case 8:
        *label = "MAC";
        snprintf(v, vs, "%s", sta_mac_is_random(e->mac) ? "random/local" : "global");
        break;
    default:
        *label = "Vendor";
        snprintf(v, vs, "no OUI data");
        break;
    }
}

void view_sta_detail(Canvas* c, const UiCtx* x) {
    const Session* s = x->s;
    UiState* ui = x->ui;
    int i = sta_table_find(&s->sta, ui->sta_detail_mac);
    char mac[18];
    wrf_format_mac(ui->sta_detail_mac, mac);
    ui_status_bar(c, mac, NULL);
    if(i < 0) {
        ui_message(c, "Station removed", "(not seen for 5 min)", NULL);
        ui_hint_bar(c, UiKeyBack, "Back", UiKeyNone, NULL);
        return;
    }
    const StaInfo* e = &s->sta.e[i];
    if(ui->sta_detail_scroll > STA_DETAIL_LINES - STA_DETAIL_VISIBLE)
        ui->sta_detail_scroll = STA_DETAIL_LINES - STA_DETAIL_VISIBLE;
    for(int r = 0; r < STA_DETAIL_VISIBLE; r++) {
        const char* label;
        char v[40];
        sta_detail_line(x, e, ui->sta_detail_scroll + r, &label, v, sizeof(v));
        ui_detail_row(c, DETAIL_BL0 + r * DETAIL_PITCH, label, v);
    }
    ui_scrollbar_at(c, UI_TOP, 4 * DETAIL_PITCH + 2, ui->sta_detail_scroll, STA_DETAIL_VISIBLE, STA_DETAIL_LINES);
    bool can_search = session_fast_mode_available(s);
    ui_hint_bar(c, can_search ? UiKeyOk : UiKeyNone, can_search ? "Search" : NULL, UiKeyRight, "Legend");
}

/* ---------------- channel map ---------------- */

/* 2.4 GHz: least congested of 1/6/11, counting overlapping neighbours (within 2 channels).
 * Ties keep the lower channel. This is the channel to put your own AP on. */
static int quiet_channel_24(const ChannelCount* cc, uint16_t n) {
    static const int cand[3] = {1, 6, 11};
    int best = cand[0], best_w = -1;
    for(int k = 0; k < 3; k++) {
        int w = 0;
        for(uint16_t i = 0; i < n; i++) {
            int d = (int)cc[i].channel - cand[k];
            if(d < 0) d = -d;
            if(d <= 2) w += cc[i].count;
        }
        if(best_w < 0 || w < best_w) {
            best_w = w;
            best = cand[k];
        }
    }
    return best;
}

/* 5 GHz channels do not overlap: the quietest SEEN channel is the one with the fewest APs.
 * Truly empty channels are quieter still but are not in the scan, so this is "of those in use". */
static int quiet_channel_5(const ChannelCount* cc, uint16_t n) {
    if(n == 0) return 0;
    int best = cc[0].channel;
    uint8_t best_c = cc[0].count;
    for(uint16_t i = 1; i < n; i++)
        if(cc[i].count < best_c) {
            best_c = cc[i].count;
            best = cc[i].channel;
        }
    return best;
}

void view_channels(Canvas* c, const UiCtx* x) {
    bool b5 = x->ui->chan_5g;
    ChannelCount cc[32];
    uint16_t n = ap_table_channel_map(&x->s->table, b5, cc, 32);
    int quiet = b5 ? quiet_channel_5(cc, n) : quiet_channel_24(cc, n);
    char right[20];
    if(quiet > 0)
        snprintf(right, sizeof(right), "quiet %d", quiet);
    else
        snprintf(right, sizeof(right), "APs/ch");
    ui_status_bar(c, b5 ? "Channels 5 GHz" : "Channels 2.4 GHz", right);
    canvas_set_font(c, FontSecondary);
    const int base = 52, hmax = 30;
    uint8_t maxc = 1;
    for(uint16_t i = 0; i < n; i++)
        if(cc[i].count > maxc) maxc = cc[i].count;
    char lbl[8];
    if(!b5) {
        for(int ch = 1; ch <= 13; ch++) {
            int bx = 3 + (ch - 1) * 9;
            uint8_t cnt = 0;
            for(uint16_t i = 0; i < n; i++)
                if(cc[i].channel == ch) cnt = cc[i].count;
            int h = cnt * hmax / maxc;
            if(cnt) {
                canvas_draw_box(c, bx, base - h, 7, (size_t)h);
                snprintf(lbl, sizeof(lbl), "%u", cnt);
                canvas_draw_str_aligned(c, bx + 4, base - h - 1, AlignCenter, AlignBottom, lbl);
            } else {
                canvas_draw_line(c, bx, base - 1, bx + 6, base - 1);
            }
            snprintf(lbl, sizeof(lbl), "%d", ch);
            canvas_draw_str_aligned(c, bx + 4, UI_HINT_BL, AlignCenter, AlignBottom, lbl);
            if(ch == quiet) canvas_draw_line(c, bx, UI_HINT_BL + 1, bx + 6, UI_HINT_BL + 1);
        }
    } else if(n == 0) {
        ui_message(c, "No 5 GHz networks", "in the last scan.", NULL);
    } else {
        uint16_t shown = n > 12 ? 12 : n;
        int w = 124 / shown;
        for(uint16_t i = 0; i < shown; i++) {
            int bx = 2 + i * w;
            int h = cc[i].count * hmax / maxc;
            canvas_draw_box(c, bx, base - h, (size_t)(w - 2), (size_t)h);
            snprintf(lbl, sizeof(lbl), "%u", cc[i].count);
            canvas_draw_str_aligned(c, bx + (w - 2) / 2, base - h - 1, AlignCenter, AlignBottom, lbl);
            snprintf(lbl, sizeof(lbl), "%u", cc[i].channel);
            canvas_draw_str_aligned(c, bx + (w - 2) / 2, UI_HINT_BL, AlignCenter, AlignBottom, lbl);
            if(cc[i].channel == quiet)
                canvas_draw_line(c, bx, UI_HINT_BL + 1, bx + w - 3, UI_HINT_BL + 1);
        }
        if(n > shown) canvas_draw_str_aligned(c, UI_W - 2, 19, AlignRight, AlignBottom, "+more");
    }
    canvas_draw_line(c, 0, base + 1, UI_W - 1, base + 1);
}

void view_dialog(Canvas* c, const UiCtx* x) {
    const UiState* ui = x->ui;
    if(!ui->dlg_title) return;
    ui_dialog(c, ui->dlg_title, ui->dlg_l1, ui->dlg_l2, ui->dlg_l3, "Close");
}
