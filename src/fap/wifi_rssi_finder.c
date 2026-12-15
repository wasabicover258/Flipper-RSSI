/*
 * WiFi RSSI Finder – Flipper Zero app for the 5Ghost (BW16 / RTL8720DN) board.
 *
 * Passive AP overview (2.4 + 5 GHz), channel map and an RSSI based search aid for
 * ONE user selected BSSID. RSSI shows a relative trend only, never a distance.
 *
 * Talks to the board over the GPIO USART. The original 5Ghost app is not modified;
 * this app has its own appid and data directory.
 *
 * SPDX-License-Identifier: MIT
 */
#include <furi.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/text_box.h>
#include <gui/modules/variable_item_list.h>
#include <stdio.h>
#include <string.h>

#include "ap_table.h"
#include "protocol.h"
#include "rssi_filter.h"
#include "session.h"
#include "storage.h"
#include "uart_client.h"

#define APP_VERSION   "0.1.0"
#define TICK_MS       100u
#define DBG_LINES     8u
#define DBG_LINE_LEN  64u
#define PENDING_MAX   16u
#define LIST_ROWS     4

typedef enum {
    ViewMenu = 0,
    ViewScan,
    ViewList,
    ViewTrack,
    ViewChan,
    ViewInfo,
    ViewSettings,
    ViewAbout,
} ViewId;

typedef enum {
    MenuScan = 0,
    MenuList,
    MenuChan,
    MenuInfo,
    MenuSettings,
    MenuAbout,
} MenuItem;

typedef struct App App;

typedef struct {
    App* app;
} ViewCtx;

typedef struct {
    uint32_t t;
    int16_t raw;
    int16_t smoothed;
    uint16_t ch;
} PendingSample;

struct App {
    Gui* gui;
    ViewDispatcher* vd;
    Submenu* menu;
    View* v_scan;
    View* v_list;
    View* v_track;
    View* v_chan;
    TextBox* info;
    FuriString* info_text;
    VariableItemList* settings_list;
    TextBox* about;

    FuriMutex* mutex; /* guards session, debug ring and pending samples */
    Session* session;
    UartClient* uart;
    WrfSettings cfg;
    WrfCsv* csv;
    bool uart_unavailable;

    ViewId current;
    uint16_t list_sel;
    uint16_t list_top;
    ApSort sort;
    bool chan_5g;
    bool track_graph;
    uint32_t scan_started;

    char target_ssid[WRF_SSID_BUF];
    uint8_t target_bssid[6];

    char dbg[DBG_LINES][DBG_LINE_LEN];
    uint8_t dbg_head;
    uint8_t dbg_count;

    PendingSample pend[PENDING_MAX];
    uint8_t pend_n;
    uint32_t pend_dropped;
};

static uint32_t now_ms(void) {
    return furi_get_tick(); /* 1 tick = 1 ms on the Flipper Zero */
}

/* ---------------- session glue ---------------- */

static void on_send(const char* cmd, void* ctx) {
    App* app = ctx;
    if(app->uart) uart_client_send(app->uart, cmd);
}

static void on_sample(const uint8_t bssid[6], uint16_t ch, int16_t raw, uint32_t t, void* ctx) {
    UNUSED(bssid);
    App* app = ctx; /* called with app->mutex held */
    if(!app->csv) return;
    if(app->pend_n >= PENDING_MAX) {
        app->pend_dropped++;
        return;
    }
    PendingSample* p = &app->pend[app->pend_n++];
    p->t = t;
    p->raw = raw;
    p->smoothed = app->session->filter.smoothed;
    p->ch = ch;
}

static void on_line(const char* line, void* ctx) {
    App* app = ctx; /* UART worker thread */
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    if(app->cfg.debug) {
        snprintf(app->dbg[app->dbg_head], DBG_LINE_LEN, "%s", line);
        app->dbg_head = (uint8_t)((app->dbg_head + 1) % DBG_LINES);
        if(app->dbg_count < DBG_LINES) app->dbg_count++;
    }
    session_on_line(app->session, line, now_ms());
    furi_mutex_release(app->mutex);
}

static void apply_settings(App* app) {
    Session* s = app->session;
    s->cfg.scan_three_rounds = app->cfg.scan_three_rounds;
    s->cfg.allow_fast_mode = app->cfg.allow_fast;
    session_set_interval(s, (uint32_t)app->cfg.interval_s * 1000u);
    session_set_filter(s, app->cfg.filter_window, (RssiMode)app->cfg.filter_mode);
}

/* ---------------- helpers ---------------- */

static void redraw(View* v) {
    with_view_model(v, ViewCtx * m, { UNUSED(m); }, true);
}

static void show(App* app, ViewId id) {
    app->current = id;
    view_dispatcher_switch_to_view(app->vd, id);
}

static void draw_header(Canvas* c, const char* title, const char* right) {
    canvas_set_font(c, FontPrimary);
    canvas_draw_str(c, 2, 10, title);
    if(right) {
        canvas_set_font(c, FontSecondary);
        canvas_draw_str_aligned(c, 126, 10, AlignRight, AlignBottom, right);
    }
    canvas_draw_line(c, 0, 12, 127, 12);
    canvas_set_font(c, FontSecondary);
}

static void fmt_ssid(const WrfAp* ap, char* out, size_t size, size_t max_chars) {
    const char* name = ap->hidden || !ap->ssid[0] ? "<versteckt>" : ap->ssid;
    size_t n = strlen(name);
    if(n > max_chars && max_chars > 2) {
        snprintf(out, size, "%.*s..", (int)(max_chars - 2), name);
    } else {
        snprintf(out, size, "%s", name);
    }
}

static void draw_no_uart(Canvas* c) {
    canvas_draw_str(c, 2, 26, "USART belegt / nicht frei.");
    canvas_draw_str(c, 2, 38, "Andere GPIO-App beenden,");
    canvas_draw_str(c, 2, 50, "dann diese App neu starten.");
}

/* ---------------- scan view ---------------- */

static void scan_draw(Canvas* c, void* model) {
    App* app = ((ViewCtx*)model)->app;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    Session* s = app->session;
    draw_header(c, "Passiver Scan", "2.4+5G");
    if(app->uart_unavailable) {
        draw_no_uart(c);
    } else if(s->state == SessionError) {
        canvas_draw_str(c, 2, 26, "Fehler:");
        canvas_draw_str(c, 2, 38, s->error);
        canvas_draw_str(c, 2, 60, "OK: erneut  Back: Menue");
    } else {
        char buf[40];
        uint32_t el = (now_ms() - app->scan_started) / 1000u;
        snprintf(buf, sizeof(buf), "Laeuft... %lus (ca. 11s)", (unsigned long)el);
        canvas_draw_str(c, 2, 26, buf);
        snprintf(buf, sizeof(buf), "Empfangene APs: %u", s->scan_aps);
        canvas_draw_str(c, 2, 38, buf);
        if(s->have_ident) {
            snprintf(buf, sizeof(buf), "Board: %s %s", s->ident.brand, s->ident.fw);
        } else {
            snprintf(buf, sizeof(buf), "Board: keine Kennung");
        }
        canvas_draw_str(c, 2, 50, buf);
        canvas_draw_str(c, 2, 62, "Back: Abbruch");
    }
    furi_mutex_release(app->mutex);
}

static void start_scan(App* app) {
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    if(app->session->state == SessionError) session_stop(app->session, now_ms());
    session_start_scan(app->session, now_ms());
    app->scan_started = now_ms();
    furi_mutex_release(app->mutex);
    show(app, ViewScan);
}

static bool scan_input(InputEvent* e, void* ctx) {
    App* app = ctx;
    if(e->type != InputTypeShort) return false;
    if(e->key == InputKeyBack) {
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        session_stop(app->session, now_ms());
        furi_mutex_release(app->mutex);
        show(app, ViewMenu);
        return true;
    }
    if(e->key == InputKeyOk && !app->uart_unavailable) {
        start_scan(app);
        return true;
    }
    return false;
}

/* ---------------- AP list ---------------- */

static const char* sort_name(ApSort s) {
    switch(s) {
    case ApSortSsid:
        return "SSID";
    case ApSortChannel:
        return "Kanal";
    default:
        return "RSSI";
    }
}

static void list_draw(Canvas* c, void* model) {
    App* app = ((ViewCtx*)model)->app;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    ApTable* t = &app->session->table;
    char hdr[24];
    snprintf(hdr, sizeof(hdr), "%u | %s", t->count, sort_name(app->sort));
    draw_header(c, "APs", hdr);
    if(t->count == 0) {
        canvas_draw_str(c, 2, 28, "Keine APs. OK: Scan starten");
        furi_mutex_release(app->mutex);
        return;
    }
    if(app->list_sel >= t->count) app->list_sel = t->count - 1;
    if(app->list_sel < app->list_top) app->list_top = app->list_sel;
    if(app->list_sel >= app->list_top + LIST_ROWS) app->list_top = app->list_sel - LIST_ROWS + 1;

    for(int r = 0; r < LIST_ROWS; r++) {
        uint16_t i = app->list_top + r;
        if(i >= t->count) break;
        const WrfAp* ap = &t->e[i].ap;
        int y = 22 + r * 10;
        bool sel = (i == app->list_sel);
        if(sel) {
            canvas_draw_box(c, 0, y - 8, 128, 10);
            canvas_set_color(c, ColorWhite);
        }
        char name[24], right[16];
        fmt_ssid(ap, name, sizeof(name), 13);
        canvas_draw_str(c, 2, y, name);
        if(ap->rssi == WRF_RSSI_INVALID) {
            snprintf(right, sizeof(right), "%s%u ?", wrf_channel_is_5ghz(ap->channel) ? "5G" : "2G", ap->channel);
        } else {
            snprintf(
                right, sizeof(right), "%s%u %d", wrf_channel_is_5ghz(ap->channel) ? "5G" : "2G", ap->channel, ap->rssi);
        }
        canvas_draw_str_aligned(c, 126, y, AlignRight, AlignBottom, right);
        canvas_set_color(c, ColorBlack);
    }
    /* footer: BSSID + security of the selection (SSID alone is not unique) */
    const WrfAp* ap = &t->e[app->list_sel].ap;
    char mac[18], foot[40];
    wrf_format_mac(ap->bssid, mac);
    const char* pmf = ap->pmf >= 2 ? " PMF!" : (ap->pmf == 1 ? " PMF" : "");
    snprintf(foot, sizeof(foot), "%s %s%s", mac, wrf_security_label(ap->security), pmf);
    canvas_draw_line(c, 0, 53, 127, 53);
    canvas_draw_str(c, 1, 62, foot);
    if(app->session->state == SessionStopping) canvas_draw_str_aligned(c, 126, 10, AlignRight, AlignBottom, "warte..");
    furi_mutex_release(app->mutex);
}

static void open_list(App* app) {
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    ap_table_sort(&app->session->table, app->sort);
    furi_mutex_release(app->mutex);
    show(app, ViewList);
}

static bool list_input(InputEvent* e, void* ctx) {
    App* app = ctx;
    if(e->type != InputTypeShort && e->type != InputTypeRepeat) return false;
    bool consumed = true;
    bool start_tracking = false;
    bool rescan = false;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    ApTable* t = &app->session->table;
    switch(e->key) {
    case InputKeyUp:
        if(t->count) app->list_sel = app->list_sel ? app->list_sel - 1 : t->count - 1;
        break;
    case InputKeyDown:
        if(t->count) app->list_sel = (uint16_t)((app->list_sel + 1) % t->count);
        break;
    case InputKeyLeft:
    case InputKeyRight:
        if(e->type == InputTypeShort) {
            app->sort = (ApSort)((app->sort + (e->key == InputKeyRight ? 1 : 2)) % 3);
            ap_table_sort(t, app->sort);
            app->list_sel = 0;
            app->list_top = 0;
        }
        break;
    case InputKeyOk:
        if(e->type != InputTypeShort) break;
        if(t->count == 0) {
            rescan = true;
        } else if(app->session->state != SessionStopping && app->list_sel < t->count) {
            const WrfAp* ap = &t->e[app->list_sel].ap;
            memcpy(app->target_bssid, ap->bssid, 6);
            fmt_ssid(ap, app->target_ssid, sizeof(app->target_ssid), 32);
            if(session_track(app->session, app->list_sel, now_ms())) start_tracking = true;
        }
        break;
    case InputKeyBack:
        if(e->type != InputTypeShort) break;
        furi_mutex_release(app->mutex);
        show(app, ViewMenu);
        return true;
    default:
        consumed = false;
        break;
    }
    furi_mutex_release(app->mutex);
    if(rescan && !app->uart_unavailable) start_scan(app);
    if(start_tracking) {
        if(app->cfg.csv_log && !app->csv) app->csv = wrf_csv_open(app->target_ssid, app->target_bssid);
        app->track_graph = false;
        show(app, ViewTrack);
    }
    return consumed;
}

/* ---------------- tracking view ---------------- */

static void draw_trend(Canvas* c, int x, int y, RssiTrend tr) {
    switch(tr) {
    case RssiTrendUp:
        canvas_draw_triangle(c, x, y, 11, 7, CanvasDirectionBottomToTop);
        break;
    case RssiTrendDown:
        canvas_draw_triangle(c, x, y, 11, 7, CanvasDirectionTopToBottom);
        break;
    case RssiTrendFlat:
        canvas_draw_box(c, x - 5, y - 1, 11, 3);
        break;
    default:
        canvas_draw_str_aligned(c, x, y + 4, AlignCenter, AlignBottom, "?");
        break;
    }
}

static void track_draw_main(Canvas* c, App* app) {
    Session* s = app->session;
    RssiFilter* f = &s->filter;
    char buf[48], mac[18];

    canvas_set_font(c, FontPrimary);
    char name[24];
    snprintf(name, sizeof(name), "%.20s", app->target_ssid);
    canvas_draw_str(c, 2, 10, name);
    canvas_set_font(c, FontSecondary);
    wrf_format_mac(s->target, mac);
    snprintf(buf, sizeof(buf), "%s ch%u", mac, s->target_channel);
    canvas_draw_str(c, 2, 19, buf);
    canvas_draw_line(c, 0, 21, 127, 21);

    if(s->state == SessionError) {
        canvas_draw_str(c, 2, 34, "Fehler:");
        canvas_draw_str(c, 2, 44, s->error);
        canvas_draw_str(c, 2, 62, "Back: zur Liste");
        return;
    }

    /* smoothed value, big */
    canvas_set_font(c, FontPrimary);
    if(f->smoothed == RSSI_NONE) {
        snprintf(buf, sizeof(buf), "--- dBm");
    } else {
        snprintf(buf, sizeof(buf), "%d dBm", f->smoothed);
    }
    canvas_draw_str(c, 2, 34, buf);
    draw_trend(c, 70, 30, f->trend);

    /* signal bars: display scale only */
    uint8_t bars = rssi_bars(f->smoothed, 8);
    for(uint8_t i = 0; i < 8; i++) {
        int h = 2 + i * 2;
        int x = 86 + i * 5;
        if(i < bars) {
            canvas_draw_box(c, x, 36 - h, 4, h);
        } else {
            canvas_draw_frame(c, x, 36 - h, 4, h);
        }
    }

    canvas_set_font(c, FontSecondary);
    char raw[8], peak[8];
    if(f->last_raw == RSSI_NONE) snprintf(raw, sizeof(raw), "--");
    else snprintf(raw, sizeof(raw), "%d", f->last_raw);
    if(f->peak == RSSI_NONE) snprintf(peak, sizeof(peak), "--");
    else snprintf(peak, sizeof(peak), "%d", f->peak);
    snprintf(buf, sizeof(buf), "roh %s  Peak %s  %s%u", raw, peak, f->mode == RssiModeMean ? "Mw" : "Med", f->window);
    canvas_draw_str(c, 2, 45, buf);

    uint32_t age = rssi_filter_age_ms(f, now_ms());
    const char* mode = s->mode == TrackModeFast ? "Fast" : (s->sweep_in_flight ? "Sweep.." : "Pause");
    if(age == UINT32_MAX) {
        snprintf(buf, sizeof(buf), "keine Messung  [%s]", mode);
    } else {
        snprintf(buf, sizeof(buf), "vor %lus  n=%lu miss=%lu [%s]", (unsigned long)(age / 1000u),
                 (unsigned long)f->total_samples, (unsigned long)f->missed_samples, mode);
    }
    canvas_draw_str(c, 2, 54, buf);
    canvas_draw_str(c, 2, 63, "Trend - keine Distanz!");
    if(app->csv) canvas_draw_str_aligned(c, 126, 63, AlignRight, AlignBottom, "CSV");
}

static void track_draw_graph(Canvas* c, App* app) {
    RssiFilter* f = &app->session->filter;
    const int x0 = 18, y_top = 2, h = 50;
    const int lo = -100, hi = -30;
    canvas_set_font(c, FontSecondary);
    canvas_draw_str(c, 0, 8, "-30");
    canvas_draw_str(c, 0, y_top + h, "-100");
    canvas_draw_frame(c, x0 - 1, y_top, 128 - x0 + 1, h + 1);
    uint16_t n = f->hist_count;
    uint16_t start = n > 108 ? n - 108 : 0;
    int prev_x = -1, prev_y = -1;
    for(uint16_t i = start; i < n; i++) {
        RssiSample smp;
        int16_t sm;
        rssi_filter_history_at(f, i, &smp, &sm);
        int x = x0 + (i - start);
        if(smp.raw == RSSI_NONE) {
            canvas_draw_dot(c, x, y_top + h - 1); /* miss marker on the baseline */
            prev_x = -1;
            continue;
        }
        int v = sm == RSSI_NONE ? smp.raw : sm;
        if(v < lo) v = lo;
        if(v > hi) v = hi;
        int y = y_top + h - 1 - (v - lo) * (h - 2) / (hi - lo);
        if(prev_x >= 0) canvas_draw_line(c, prev_x, prev_y, x, y);
        else canvas_draw_dot(c, x, y);
        prev_x = x;
        prev_y = y;
    }
    if(f->peak != RSSI_NONE) {
        int v = f->peak < lo ? lo : (f->peak > hi ? hi : f->peak);
        int y = y_top + h - 1 - (v - lo) * (h - 2) / (hi - lo);
        for(int x = x0; x < 127; x += 4) canvas_draw_dot(c, x, y);
    }
    char buf[40];
    if(f->smoothed == RSSI_NONE) {
        snprintf(buf, sizeof(buf), "Verlauf  (. = nicht gesehen)");
    } else {
        snprintf(buf, sizeof(buf), "Verlauf %d dBm  - - Peak", f->smoothed);
    }
    canvas_draw_str(c, 0, 63, buf);
}

static void track_draw(Canvas* c, void* model) {
    App* app = ((ViewCtx*)model)->app;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    if(app->track_graph) {
        track_draw_graph(c, app);
    } else {
        track_draw_main(c, app);
    }
    furi_mutex_release(app->mutex);
}

static void close_csv(App* app) {
    if(app->csv) {
        wrf_csv_close(app->csv);
        app->csv = NULL;
    }
}

static void flush_pending(App* app) {
    /* called with mutex held; SD writes are short */
    if(!app->csv) {
        app->pend_n = 0;
        return;
    }
    for(uint8_t i = 0; i < app->pend_n; i++) {
        PendingSample* p = &app->pend[i];
        wrf_csv_write(app->csv, p->t, app->session->target, p->ch, p->raw, p->smoothed);
    }
    app->pend_n = 0;
}

static bool track_input(InputEvent* e, void* ctx) {
    App* app = ctx;
    if(e->type != InputTypeShort) return false;
    switch(e->key) {
    case InputKeyBack:
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        session_stop(app->session, now_ms());
        flush_pending(app);
        furi_mutex_release(app->mutex);
        close_csv(app);
        open_list(app);
        return true;
    case InputKeyOk:
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        rssi_filter_reset_peak(&app->session->filter);
        furi_mutex_release(app->mutex);
        redraw(app->v_track);
        return true;
    case InputKeyUp:
    case InputKeyDown:
        app->track_graph = !app->track_graph;
        redraw(app->v_track);
        return true;
    default:
        return false;
    }
}

/* ---------------- channel map ---------------- */

static void chan_draw(Canvas* c, void* model) {
    App* app = ((ViewCtx*)model)->app;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    ChannelCount cc[32];
    uint16_t n = ap_table_channel_map(&app->session->table, app->chan_5g, cc, 32);
    draw_header(c, app->chan_5g ? "Kanaele 5 GHz" : "Kanaele 2.4 GHz", "<>");
    const int base = 54, hmax = 36;
    uint8_t maxc = 1;
    for(uint16_t i = 0; i < n; i++)
        if(cc[i].count > maxc) maxc = cc[i].count;

    if(!app->chan_5g) {
        /* fixed 1..13 axis */
        for(int ch = 1; ch <= 13; ch++) {
            int x = 4 + (ch - 1) * 9;
            uint8_t cnt = 0;
            for(uint16_t i = 0; i < n; i++)
                if(cc[i].channel == ch) cnt = cc[i].count;
            int h = cnt * hmax / maxc;
            if(cnt) canvas_draw_box(c, x, base - h, 7, h);
            char lbl[4];
            snprintf(lbl, sizeof(lbl), "%d", ch);
            canvas_draw_str_aligned(c, x + 3, 63, AlignCenter, AlignBottom, lbl);
            if(cnt) {
                snprintf(lbl, sizeof(lbl), "%u", cnt);
                canvas_draw_str_aligned(c, x + 3, base - h - 1, AlignCenter, AlignBottom, lbl);
            }
        }
    } else if(n == 0) {
        canvas_draw_str(c, 2, 34, "Keine 5-GHz-APs im Scan.");
    } else {
        uint16_t shown = n > 12 ? 12 : n;
        int w = 124 / shown;
        for(uint16_t i = 0; i < shown; i++) {
            int x = 2 + i * w;
            int h = cc[i].count * hmax / maxc;
            canvas_draw_box(c, x, base - h, w - 2, h);
            char lbl[8];
            snprintf(lbl, sizeof(lbl), "%u", cc[i].channel);
            canvas_draw_str_aligned(c, x + (w - 2) / 2, 63, AlignCenter, AlignBottom, lbl);
            snprintf(lbl, sizeof(lbl), "%u", cc[i].count);
            canvas_draw_str_aligned(c, x + (w - 2) / 2, base - h - 1, AlignCenter, AlignBottom, lbl);
        }
        if(n > shown) canvas_draw_str_aligned(c, 126, 20, AlignRight, AlignBottom, "+mehr");
    }
    furi_mutex_release(app->mutex);
}

static bool chan_input(InputEvent* e, void* ctx) {
    App* app = ctx;
    if(e->type != InputTypeShort) return false;
    if(e->key == InputKeyLeft || e->key == InputKeyRight) {
        app->chan_5g = !app->chan_5g;
        redraw(app->v_chan);
        return true;
    }
    if(e->key == InputKeyBack) {
        show(app, ViewMenu);
        return true;
    }
    return false;
}

/* ---------------- info / debug ---------------- */

static void build_info(App* app) {
    FuriString* s = app->info_text;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    Session* ss = app->session;
    furi_string_printf(s, "WiFi RSSI Finder %s\n", APP_VERSION);
    if(app->uart_unavailable) furi_string_cat_printf(s, "USART: NICHT verfuegbar\n");
    if(ss->have_ident) {
        furi_string_cat_printf(
            s,
            "Board: %s\nFirmware: %s\nProtokoll: %d\nCaps: %s\nFeat: %s\n",
            ss->ident.brand,
            ss->ident.fw,
            ss->ident.proto,
            ss->ident.caps[0] ? ss->ident.caps : "-",
            ss->ident.feat[0] ? ss->ident.feat : "-");
    } else {
        furi_string_cat_printf(s, "Board: keine IDENT-Antwort\n");
    }
    furi_string_cat_printf(
        s,
        "Modus: %s\nZustand: %s\nSweeps: %lu\nAPs: %u (verworfen %u)\nDefekte Zeilen: %u\n"
        "Unbekannte Zeilen: %u\nZu lange Zeilen: %lu\nRX-Ueberlauf: %lu\nLetzter FW-Fehler: %s\n",
        session_fast_mode_available(ss) ? "schnell (RSSI_START)" : "kompatibel (LISTAP)",
        session_state_name(ss->state),
        (unsigned long)ss->sweeps_done,
        ss->table.count,
        ss->table.dropped,
        ss->malformed_lines,
        ss->unknown_lines,
        (unsigned long)uart_client_dropped_lines(app->uart),
        (unsigned long)uart_client_rx_overflows(app->uart),
        ss->last_fw_error[0] ? ss->last_fw_error : "-");
    if(app->pend_dropped) furi_string_cat_printf(s, "CSV verworfen: %lu\n", (unsigned long)app->pend_dropped);
    if(app->cfg.debug) {
        furi_string_cat_printf(s, "--- letzte UART-Zeilen ---\n");
        for(uint8_t k = 0; k < app->dbg_count; k++) {
            uint8_t idx = (uint8_t)((app->dbg_head + DBG_LINES - app->dbg_count + k) % DBG_LINES);
            furi_string_cat_printf(s, "%s\n", app->dbg[idx]);
        }
    } else {
        furi_string_cat_printf(s, "(Rohzeilen: Debug in Einstellungen)\n");
    }
    furi_mutex_release(app->mutex);
    text_box_reset(app->info);
    text_box_set_font(app->info, TextBoxFontText);
    text_box_set_text(app->info, furi_string_get_cstr(s));
}

/* ---------------- settings ---------------- */

static const uint8_t WINDOW_VALUES[] = {1, 3, 5, 7, 9, 15};
static const uint16_t INTERVAL_VALUES[] = {0, 2, 5, 10, 30};
static const char* const ON_OFF[] = {"aus", "an"};

static void set_window(VariableItem* it) {
    App* app = variable_item_get_context(it);
    uint8_t i = variable_item_get_current_value_index(it);
    app->cfg.filter_window = WINDOW_VALUES[i];
    char b[4];
    snprintf(b, sizeof(b), "%u", WINDOW_VALUES[i]);
    variable_item_set_current_value_text(it, b);
}
static void set_mode(VariableItem* it) {
    App* app = variable_item_get_context(it);
    app->cfg.filter_mode = variable_item_get_current_value_index(it);
    variable_item_set_current_value_text(it, app->cfg.filter_mode ? "Mittel" : "Median");
}
static void set_interval(VariableItem* it) {
    App* app = variable_item_get_context(it);
    uint8_t i = variable_item_get_current_value_index(it);
    app->cfg.interval_s = INTERVAL_VALUES[i];
    char b[8];
    snprintf(b, sizeof(b), "%us", INTERVAL_VALUES[i]);
    variable_item_set_current_value_text(it, b);
}
#define BOOL_SETTER(fn, field)                                           \
    static void fn(VariableItem* it) {                                   \
        App* app = variable_item_get_context(it);                        \
        app->cfg.field = variable_item_get_current_value_index(it) != 0; \
        variable_item_set_current_value_text(it, ON_OFF[app->cfg.field]); \
    }
BOOL_SETTER(set_rounds, scan_three_rounds)
BOOL_SETTER(set_csv, csv_log)
BOOL_SETTER(set_debug, debug)
BOOL_SETTER(set_fast, allow_fast)

static void build_settings(App* app) {
    VariableItemList* l = app->settings_list;
    variable_item_list_reset(l);
    VariableItem* it;
    char b[8];

    it = variable_item_list_add(l, "Glaettung Fenster", COUNT_OF(WINDOW_VALUES), set_window, app);
    uint8_t wi = 2;
    for(uint8_t i = 0; i < COUNT_OF(WINDOW_VALUES); i++)
        if(WINDOW_VALUES[i] == app->cfg.filter_window) wi = i;
    variable_item_set_current_value_index(it, wi);
    snprintf(b, sizeof(b), "%u", WINDOW_VALUES[wi]);
    variable_item_set_current_value_text(it, b);

    it = variable_item_list_add(l, "Glaettung Art", 2, set_mode, app);
    variable_item_set_current_value_index(it, app->cfg.filter_mode ? 1 : 0);
    variable_item_set_current_value_text(it, app->cfg.filter_mode ? "Mittel" : "Median");

    it = variable_item_list_add(l, "Pause zw. Sweeps", COUNT_OF(INTERVAL_VALUES), set_interval, app);
    uint8_t ii = 0;
    for(uint8_t i = 0; i < COUNT_OF(INTERVAL_VALUES); i++)
        if(INTERVAL_VALUES[i] == app->cfg.interval_s) ii = i;
    variable_item_set_current_value_index(it, ii);
    snprintf(b, sizeof(b), "%us", INTERVAL_VALUES[ii]);
    variable_item_set_current_value_text(it, b);

    it = variable_item_list_add(l, "Scan 3 Runden", 2, set_rounds, app);
    variable_item_set_current_value_index(it, app->cfg.scan_three_rounds);
    variable_item_set_current_value_text(it, ON_OFF[app->cfg.scan_three_rounds]);

    it = variable_item_list_add(l, "CSV-Log", 2, set_csv, app);
    variable_item_set_current_value_index(it, app->cfg.csv_log);
    variable_item_set_current_value_text(it, ON_OFF[app->cfg.csv_log]);

    it = variable_item_list_add(l, "Schnellmodus", 2, set_fast, app);
    variable_item_set_current_value_index(it, app->cfg.allow_fast);
    variable_item_set_current_value_text(it, ON_OFF[app->cfg.allow_fast]);

    it = variable_item_list_add(l, "Debug", 2, set_debug, app);
    variable_item_set_current_value_index(it, app->cfg.debug);
    variable_item_set_current_value_text(it, ON_OFF[app->cfg.debug]);
}

/* ---------------- menu / navigation ---------------- */

static const char ABOUT_TEXT[] =
    "WiFi RSSI Finder " APP_VERSION "\n"
    "Eigenstaendige App fuer das 5Ghost-Board (BW16). Nicht von PINGEQUA.\n\n"
    "Funktion: passiver AP-Scan 2.4/5 GHz, Kanaluebersicht und Suchhilfe per RSSI "
    "fuer EINE gewaehlte BSSID.\n\n"
    "RSSI ist KEINE Distanz: Antennenlage, Koerper, Waende, Reflexionen und "
    "Sendeleistung veraendern den Wert. Nur Trend und Peak beobachten.\n\n"
    "Im Kompatibilitaetsmodus kommt ca. alle 11 s ein Messwert (ein LISTAP-Sweep).\n\n"
    "Sendet nur HELLO, LISTAP, STOP (und RSSI_START/STOP bei eigener Firmware). "
    "Keine Stoer-, Deauth- oder Capture-Funktionen.\n\n"
    "Nur in eigenen oder ausdruecklich erlaubten Umgebungen verwenden.\n"
    "Daten: /ext/apps_data/wifi_rssi_finder/";

static void menu_cb(void* ctx, uint32_t index) {
    App* app = ctx;
    switch(index) {
    case MenuScan:
        start_scan(app);
        break;
    case MenuList:
        open_list(app);
        break;
    case MenuChan:
        show(app, ViewChan);
        break;
    case MenuInfo:
        build_info(app);
        show(app, ViewInfo);
        break;
    case MenuSettings:
        build_settings(app);
        show(app, ViewSettings);
        break;
    case MenuAbout:
        show(app, ViewAbout);
        break;
    default:
        break;
    }
}

static bool navigation_cb(void* ctx) {
    App* app = ctx;
    switch(app->current) {
    case ViewMenu:
        return false; /* exit app */
    case ViewSettings:
        wrf_settings_save(&app->cfg);
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        apply_settings(app);
        furi_mutex_release(app->mutex);
        show(app, ViewMenu);
        return true;
    default:
        show(app, ViewMenu);
        return true;
    }
}

static void tick_cb(void* ctx) {
    App* app = ctx;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    session_tick(app->session, now_ms());
    flush_pending(app);
    SessionState st = app->session->state;
    furi_mutex_release(app->mutex);

    switch(app->current) {
    case ViewScan:
        if(st == SessionApList) {
            app->list_sel = 0;
            app->list_top = 0;
            open_list(app);
        } else {
            redraw(app->v_scan);
        }
        break;
    case ViewList:
        redraw(app->v_list);
        break;
    case ViewTrack:
        redraw(app->v_track);
        break;
    default:
        break;
    }
}

static View* make_view(App* app, ViewDrawCallback draw, ViewInputCallback input) {
    View* v = view_alloc();
    view_allocate_model(v, ViewModelTypeLockFree, sizeof(ViewCtx));
    with_view_model(v, ViewCtx * m, { m->app = app; }, false);
    view_set_context(v, app);
    view_set_draw_callback(v, draw);
    view_set_input_callback(v, input);
    return v;
}

static App* app_alloc(void) {
    App* app = malloc(sizeof(App));
    memset(app, 0, sizeof(*app));
    app->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    app->session = malloc(sizeof(Session));

    wrf_settings_load(&app->cfg);
    SessionConfig sc;
    session_default_config(&sc);
    session_init(app->session, &sc, on_send, on_sample, app);
    apply_settings(app);

    app->gui = furi_record_open(RECORD_GUI);
    app->vd = view_dispatcher_alloc();
    view_dispatcher_set_event_callback_context(app->vd, app);
    view_dispatcher_set_navigation_event_callback(app->vd, navigation_cb);
    view_dispatcher_set_tick_event_callback(app->vd, tick_cb, furi_ms_to_ticks(TICK_MS));

    app->menu = submenu_alloc();
    submenu_set_header(app->menu, "WiFi RSSI Finder");
    submenu_add_item(app->menu, "Scan starten", MenuScan, menu_cb, app);
    submenu_add_item(app->menu, "AP-Liste / Suche", MenuList, menu_cb, app);
    submenu_add_item(app->menu, "Kanaluebersicht", MenuChan, menu_cb, app);
    submenu_add_item(app->menu, "Board-Info", MenuInfo, menu_cb, app);
    submenu_add_item(app->menu, "Einstellungen", MenuSettings, menu_cb, app);
    submenu_add_item(app->menu, "Hinweise", MenuAbout, menu_cb, app);
    view_dispatcher_add_view(app->vd, ViewMenu, submenu_get_view(app->menu));

    app->v_scan = make_view(app, scan_draw, scan_input);
    app->v_list = make_view(app, list_draw, list_input);
    app->v_track = make_view(app, track_draw, track_input);
    app->v_chan = make_view(app, chan_draw, chan_input);
    view_dispatcher_add_view(app->vd, ViewScan, app->v_scan);
    view_dispatcher_add_view(app->vd, ViewList, app->v_list);
    view_dispatcher_add_view(app->vd, ViewTrack, app->v_track);
    view_dispatcher_add_view(app->vd, ViewChan, app->v_chan);

    app->info = text_box_alloc();
    app->info_text = furi_string_alloc();
    view_dispatcher_add_view(app->vd, ViewInfo, text_box_get_view(app->info));

    app->settings_list = variable_item_list_alloc();
    view_dispatcher_add_view(app->vd, ViewSettings, variable_item_list_get_view(app->settings_list));

    app->about = text_box_alloc();
    text_box_set_font(app->about, TextBoxFontText);
    text_box_set_text(app->about, ABOUT_TEXT);
    view_dispatcher_add_view(app->vd, ViewAbout, text_box_get_view(app->about));

    view_dispatcher_attach_to_gui(app->vd, app->gui, ViewDispatcherTypeFullscreen);

    /* UART only while the app runs; closed in app_free on every exit path. */
    app->uart = uart_client_alloc(UART_CLIENT_BAUD, on_line, app);
    app->uart_unavailable = (app->uart == NULL);
    if(app->uart) {
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        session_probe(app->session, now_ms());
        furi_mutex_release(app->mutex);
    }
    return app;
}

static void app_free(App* app) {
    /* stop the board first, then release the USART */
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    if(app->uart) session_shutdown(app->session);
    flush_pending(app);
    furi_mutex_release(app->mutex);
    close_csv(app);
    if(app->uart) {
        furi_delay_ms(20); /* let STOP leave the wire */
        uart_client_free(app->uart); /* joins the worker: no more on_line calls after this */
        app->uart = NULL;
    }

    view_dispatcher_remove_view(app->vd, ViewMenu);
    view_dispatcher_remove_view(app->vd, ViewScan);
    view_dispatcher_remove_view(app->vd, ViewList);
    view_dispatcher_remove_view(app->vd, ViewTrack);
    view_dispatcher_remove_view(app->vd, ViewChan);
    view_dispatcher_remove_view(app->vd, ViewInfo);
    view_dispatcher_remove_view(app->vd, ViewSettings);
    view_dispatcher_remove_view(app->vd, ViewAbout);
    submenu_free(app->menu);
    view_free(app->v_scan);
    view_free(app->v_list);
    view_free(app->v_track);
    view_free(app->v_chan);
    text_box_free(app->info);
    furi_string_free(app->info_text);
    variable_item_list_free(app->settings_list);
    text_box_free(app->about);
    view_dispatcher_free(app->vd);
    furi_record_close(RECORD_GUI);

    free(app->session);
    furi_mutex_free(app->mutex);
    free(app);
}

int32_t wifi_rssi_finder_app(void* p) {
    UNUSED(p);
    App* app = app_alloc();
    show(app, ViewMenu);
    view_dispatcher_run(app->vd);
    app_free(app);
    return 0;
}
