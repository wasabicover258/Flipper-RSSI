/*
 * WiFi RSSI Finder – Flipper Zero app for the 5Ghost (BW16 / RTL8720DN) board.
 *
 * Passive AP overview (2.4 + 5 GHz), channel map, an RSSI based search aid for ONE user
 * selected AP or station (with a beep that gets faster and higher as the level rises) and a
 * passive station overview for one AP (own firmware only).
 * RSSI shows a relative trend only, never a distance; a passive observation never proves
 * that a device is connected.
 *
 * Talks to the board over the GPIO USART. The original 5Ghost app is not modified;
 * this app has its own appid and data directory.
 *
 * Layout: views.c draws every screen (docs/UI.md); this file holds the app glue, input
 * handling and the UART/session wiring. Drawing never sends anything.
 *
 * SPDX-License-Identifier: MIT
 */
#include <furi.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/text_box.h>
#include <gui/modules/variable_item_list.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>
#include <stdio.h>
#include <string.h>

#include "ap_table.h"
#include "beep.h"
#include "protocol.h"
#include "rssi_filter.h"
#include "session.h"
#include "storage.h"
#include "uart_client.h"
#include "views.h"

#define TICK_MS      100u
#define DBG_LINES    8u
#define DBG_LINE_LEN 64u
#define PENDING_MAX  16u

typedef enum {
    ViewMenu = 0,
    ViewScan,
    ViewList,
    ViewDetail,
    ViewTrack,
    ViewStations,
    ViewStaDetail,
    ViewChan,
    ViewInfo,
    ViewSettings,
    ViewAbout,
    ViewCount,
} ViewId;

typedef struct App App;

typedef struct {
    App* app;
    ViewId id;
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
    View* views[ViewCount]; /* own canvas views; NULL for the system modules */
    TextBox* info;
    FuriString* info_text;
    VariableItemList* settings_list;
    TextBox* about;

    FuriMutex* mutex; /* guards session, UI state, debug ring and pending samples */
    Session* session;
    UartClient* uart;
    WrfSettings cfg;
    WrfCsv* csv;

    ViewId current;
    UiState ui;

    char dbg[DBG_LINES][DBG_LINE_LEN];
    uint8_t dbg_head;
    uint8_t dbg_count;

    PendingSample pend[PENDING_MAX];
    uint8_t pend_n;
    uint32_t pend_dropped;

    NotificationApp* notif;
    FuriThread* beeper;
    volatile bool beeper_stop;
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
    app->ui.sound = app->cfg.sound;
}

/* ---------------- beep ---------------- */

/* Plays one beep per BeepTone period while the RSSI search screen is open and a usable value
 * exists. Re-evaluated every 10 ms, so a rising level shortens the pause at once. Uses the
 * notification service, which applies the Flipper's own volume setting. */
static int32_t beeper_thread(void* ctx) {
    App* app = ctx;
    uint32_t last_start = 0;
    bool have_last = false;
    while(!app->beeper_stop) {
        BeepTone t;
        bool play = false;
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        const Session* s = app->session;
        if(app->ui.sound && app->current == ViewTrack && s->state == SessionTracking &&
           s->filter.smoothed != RSSI_NONE) {
            uint32_t age = rssi_filter_age_ms(&s->filter, now_ms());
            if(age != UINT32_MAX && beep_value_usable(age, s->target_is_station))
                play = beep_tone_for_rssi(s->filter.smoothed, &t);
        }
        furi_mutex_release(app->mutex);
        if(!play) {
            have_last = false;
            furi_delay_ms(50);
            continue;
        }
        uint32_t now = now_ms();
        if(have_last && now - last_start < t.period_ms) {
            furi_delay_ms(10);
            continue;
        }
        last_start = now;
        have_last = true;
        const NotificationMessage on = {
            .type = NotificationMessageTypeSoundOn, .data.sound = {.frequency = (float)t.freq_hz, .volume = 1.0f}};
        const NotificationMessage pause = {.type = NotificationMessageTypeDelay, .data.delay = {.length = t.on_ms}};
        const NotificationMessage off = {.type = NotificationMessageTypeSoundOff};
        const NotificationSequence seq = {&on, &pause, &off, NULL};
        notification_message_block(app->notif, &seq);
    }
    return 0;
}

/* ---------------- drawing ---------------- */

typedef void (*ViewDraw)(Canvas*, const UiCtx*);

static ViewDraw draw_fn(ViewId id) {
    switch(id) {
    case ViewMenu:
        return view_menu;
    case ViewScan:
        return view_scan;
    case ViewList:
        return view_ap_list;
    case ViewDetail:
        return view_ap_detail;
    case ViewTrack:
        return view_track;
    case ViewStations:
        return view_stations;
    case ViewStaDetail:
        return view_sta_detail;
    case ViewChan:
        return view_channels;
    default:
        return NULL;
    }
}

static void draw_cb(Canvas* c, void* model) {
    ViewCtx* m = model;
    App* app = m->app;
    ViewDraw fn = draw_fn(m->id);
    if(!fn) return;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    UiCtx x = {app->session, &app->ui, now_ms()};
    canvas_clear(c);
    fn(c, &x);
    view_dialog(c, &x);
    furi_mutex_release(app->mutex);
}

static void redraw(App* app, ViewId id) {
    if(app->views[id]) with_view_model(app->views[id], ViewCtx * m, { UNUSED(m); }, true);
}

static void show(App* app, ViewId id) {
    app->current = id;
    view_dispatcher_switch_to_view(app->vd, id);
}

static void dialog(App* app, const char* title, const char* l1, const char* l2, const char* l3) {
    app->ui.dlg_title = title;
    app->ui.dlg_l1 = l1;
    app->ui.dlg_l2 = l2;
    app->ui.dlg_l3 = l3;
}

/* ---------------- actions ---------------- */

static void close_csv(App* app) {
    if(app->csv) {
        wrf_csv_close(app->csv);
        app->csv = NULL;
    }
    app->ui.csv_active = false;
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

static void start_scan(App* app) {
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    if(app->session->state == SessionError) session_stop(app->session, now_ms());
    session_start_scan(app->session, now_ms());
    app->ui.scan_started = now_ms();
    furi_mutex_release(app->mutex);
    show(app, ViewScan);
}

static void open_list(App* app) {
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    ap_table_sort(&app->session->table, app->ui.sort);
    furi_mutex_release(app->mutex);
    show(app, ViewList);
}

/* ---------------- info / debug ---------------- */

static void build_info(App* app) {
    FuriString* s = app->info_text;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    Session* ss = app->session;
    furi_string_printf(s, "WiFi RSSI Finder %s\n", APP_VERSION);
    if(app->ui.uart_unavailable) furi_string_cat_printf(s, "USART: NOT available\n");
    if(ss->have_ident) {
        furi_string_cat_printf(
            s,
            "Board: %s\nFirmware: %s\nProtocol: %d\nCaps: %s\nFeat: %s\n",
            ss->ident.brand,
            ss->ident.fw,
            ss->ident.proto,
            ss->ident.caps[0] ? ss->ident.caps : "-",
            ss->ident.feat[0] ? ss->ident.feat : "-");
    } else {
        furi_string_cat_printf(s, "Board: no IDENT answer\n");
    }
    furi_string_cat_printf(
        s,
        "Mode: %s\nState: %s\nSweeps: %lu\nAPs: %u (dropped %u)\nMalformed lines: %u\n"
        "Unknown lines: %u\nToo long lines: %lu\nRX overflow: %lu\nLast FW error: %s\n",
        session_fast_mode_available(ss) ? "fast (RSSI_START)" : "compat (LISTAP)",
        session_state_name(ss->state),
        (unsigned long)ss->sweeps_done,
        ss->table.count,
        ss->table.dropped,
        ss->malformed_lines,
        ss->unknown_lines,
        (unsigned long)uart_client_dropped_lines(app->uart),
        (unsigned long)uart_client_rx_overflows(app->uart),
        ss->last_fw_error[0] ? ss->last_fw_error : "-");
    if(session_sta_available(ss)) {
        static const char* const run[] = {"active", "waiting", "no response", "ended", "rejected"};
        furi_string_cat_printf(
            s,
            "Station scan: available\nLast run: %s, %u stations\nMalformed STA lines: %u\nTable full: %lu (FW) %u (app)\n",
            ss->sta_have_status || ss->sta_run != StaRunActive ? run[ss->sta_run] : "-",
            ss->sta.count,
            ss->sta_bad_lines,
            (unsigned long)ss->sta_status.full_drops,
            ss->sta.dropped);
    } else {
        furi_string_cat_printf(s, "Station scan: not available (needs WRF FW >= 0.2.0)\n");
    }
    if(app->pend_dropped) furi_string_cat_printf(s, "CSV dropped: %lu\n", (unsigned long)app->pend_dropped);
    if(app->cfg.debug) {
        furi_string_cat_printf(s, "--- last UART lines ---\n");
        for(uint8_t k = 0; k < app->dbg_count; k++) {
            uint8_t idx = (uint8_t)((app->dbg_head + DBG_LINES - app->dbg_count + k) % DBG_LINES);
            furi_string_cat_printf(s, "%s\n", app->dbg[idx]);
        }
    } else {
        furi_string_cat_printf(s, "(raw lines: enable Debug in Settings)\n");
    }
    furi_mutex_release(app->mutex);
    text_box_reset(app->info);
    text_box_set_font(app->info, TextBoxFontText);
    text_box_set_text(app->info, furi_string_get_cstr(s));
}

/* ---------------- settings ---------------- */

static const uint8_t WINDOW_VALUES[] = {1, 3, 5, 7, 9, 15};
static const uint16_t INTERVAL_VALUES[] = {0, 2, 5, 10, 30};
static const char* const ON_OFF[] = {"off", "on"};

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
    variable_item_set_current_value_text(it, app->cfg.filter_mode ? "Mean" : "Median");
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
BOOL_SETTER(set_sound, sound)

static void build_settings(App* app) {
    VariableItemList* l = app->settings_list;
    variable_item_list_reset(l);
    VariableItem* it;
    char b[8];

    it = variable_item_list_add(l, "Smoothing window", COUNT_OF(WINDOW_VALUES), set_window, app);
    uint8_t wi = 2;
    for(uint8_t i = 0; i < COUNT_OF(WINDOW_VALUES); i++)
        if(WINDOW_VALUES[i] == app->cfg.filter_window) wi = i;
    variable_item_set_current_value_index(it, wi);
    snprintf(b, sizeof(b), "%u", WINDOW_VALUES[wi]);
    variable_item_set_current_value_text(it, b);

    it = variable_item_list_add(l, "Smoothing type", 2, set_mode, app);
    variable_item_set_current_value_index(it, app->cfg.filter_mode ? 1 : 0);
    variable_item_set_current_value_text(it, app->cfg.filter_mode ? "Mean" : "Median");

    it = variable_item_list_add(l, "Pause between sweeps", COUNT_OF(INTERVAL_VALUES), set_interval, app);
    uint8_t ii = 0;
    for(uint8_t i = 0; i < COUNT_OF(INTERVAL_VALUES); i++)
        if(INTERVAL_VALUES[i] == app->cfg.interval_s) ii = i;
    variable_item_set_current_value_index(it, ii);
    snprintf(b, sizeof(b), "%us", INTERVAL_VALUES[ii]);
    variable_item_set_current_value_text(it, b);

    it = variable_item_list_add(l, "Scan 3 rounds", 2, set_rounds, app);
    variable_item_set_current_value_index(it, app->cfg.scan_three_rounds);
    variable_item_set_current_value_text(it, ON_OFF[app->cfg.scan_three_rounds]);

    it = variable_item_list_add(l, "CSV log", 2, set_csv, app);
    variable_item_set_current_value_index(it, app->cfg.csv_log);
    variable_item_set_current_value_text(it, ON_OFF[app->cfg.csv_log]);

    it = variable_item_list_add(l, "Fast mode", 2, set_fast, app);
    variable_item_set_current_value_index(it, app->cfg.allow_fast);
    variable_item_set_current_value_text(it, ON_OFF[app->cfg.allow_fast]);

    it = variable_item_list_add(l, "Search beep", 2, set_sound, app);
    variable_item_set_current_value_index(it, app->cfg.sound);
    variable_item_set_current_value_text(it, ON_OFF[app->cfg.sound]);

    it = variable_item_list_add(l, "Debug", 2, set_debug, app);
    variable_item_set_current_value_index(it, app->cfg.debug);
    variable_item_set_current_value_text(it, ON_OFF[app->cfg.debug]);
}

/* ---------------- input ---------------- */

static bool is_press(const InputEvent* e) {
    return e->type == InputTypeShort || e->type == InputTypeRepeat;
}

static void step(uint16_t* sel, uint16_t count, bool down) {
    if(!count) return;
    if(down) *sel = (uint16_t)((*sel + 1) % count);
    else *sel = *sel ? (uint16_t)(*sel - 1) : (uint16_t)(count - 1);
}

static bool input_menu(App* app, const InputEvent* e) {
    if(e->key == InputKeyUp || e->key == InputKeyDown) {
        step(&app->ui.menu_sel, MenuCount, e->key == InputKeyDown);
        return true;
    }
    if(e->key != InputKeyOk || e->type != InputTypeShort) return false;
    switch(app->ui.menu_sel) {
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
    default:
        show(app, ViewAbout);
        break;
    }
    return true;
}

static bool input_scan(App* app, const InputEvent* e) {
    if(e->type != InputTypeShort) return false;
    if(e->key == InputKeyBack) {
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        session_stop(app->session, now_ms());
        furi_mutex_release(app->mutex);
        show(app, ViewMenu);
        return true;
    }
    if(e->key == InputKeyOk && !app->ui.uart_unavailable) {
        start_scan(app);
        return true;
    }
    return false;
}

static bool input_list(App* app, const InputEvent* e) {
    Session* s = app->session;
    UiState* ui = &app->ui;
    bool rescan = false, open_detail = false;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    ApTable* t = &s->table;
    switch(e->key) {
    case InputKeyUp:
    case InputKeyDown:
        step(&ui->list_sel, t->count, e->key == InputKeyDown);
        if(ui->list_sel < t->count) memcpy(ui->sel_bssid, t->e[ui->list_sel].ap.bssid, 6);
        ui->sel_valid = t->count > 0;
        break;
    case InputKeyLeft:
    case InputKeyRight:
        if(e->type == InputTypeShort) {
            ui->sort = (ApSort)((ui->sort + (e->key == InputKeyRight ? 1 : 2)) % 3);
            ap_table_sort(t, ui->sort); /* the cursor stays on sel_bssid */
        }
        break;
    case InputKeyOk:
        if(e->type != InputTypeShort) break;
        if(t->count == 0) rescan = true;
        else if(ui->list_sel < t->count) {
            memcpy(ui->detail_bssid, t->e[ui->list_sel].ap.bssid, 6);
            open_detail = true;
        }
        break;
    default:
        break;
    }
    furi_mutex_release(app->mutex);
    if(e->key == InputKeyBack) {
        if(e->type != InputTypeShort) return false;
        show(app, ViewMenu);
        return true;
    }
    if(rescan && !ui->uart_unavailable) start_scan(app);
    if(open_detail) show(app, ViewDetail);
    return true;
}

static bool input_detail(App* app, const InputEvent* e) {
    if(e->type != InputTypeShort) return false;
    Session* s = app->session;
    UiState* ui = &app->ui;
    if(e->key == InputKeyBack) {
        show(app, ViewList);
        return true;
    }
    bool to_track = false, to_sta = false;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    int i = ap_table_find(&s->table, ui->detail_bssid);
    if(i >= 0 && e->key == InputKeyOk) {
        if(s->state == SessionStopping) {
            dialog(app, "Board busy", "A scan is still running.", "Please wait a moment.", NULL);
        } else if(session_track(s, (uint16_t)i, now_ms())) {
            view_ssid(&s->table.e[i].ap, ui->target_ssid, sizeof(ui->target_ssid));
            to_track = true;
        }
    } else if(i >= 0 && e->key == InputKeyRight) {
        switch(session_sta_start(s, (uint16_t)i, now_ms())) {
        case StaStartOk:
            view_ssid(&s->table.e[i].ap, ui->sta_ssid, sizeof(ui->sta_ssid));
            ui->sta_sel = 0;
            ui->sta_top = 0;
            ui->sta_sel_valid = false;
            to_sta = true;
            break;
        case StaStartUnsupported:
            dialog(app, "Not available", "The station scan needs", "WRF firmware 0.2.0 or later.", "Board info shows the version.");
            break;
        case StaStartBusy:
            dialog(app, "Board busy", "A scan is still running.", "Please wait a moment.", NULL);
            break;
        default:
            break;
        }
    }
    furi_mutex_release(app->mutex);
    if(to_track) {
        if(app->cfg.csv_log && !app->csv) {
            app->csv = wrf_csv_open(ui->target_ssid, ui->detail_bssid);
            ui->csv_active = app->csv != NULL;
        }
        ui->track_graph = false;
        show(app, ViewTrack);
    } else if(to_sta) {
        show(app, ViewStations);
    }
    return true;
}

static bool input_track(App* app, const InputEvent* e) {
    if(e->type != InputTypeShort) return false;
    switch(e->key) {
    case InputKeyBack: {
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        bool station = app->session->target_is_station;
        session_stop(app->session, now_ms());
        flush_pending(app);
        /* back from a station search: continue the station overview of the same AP */
        if(station) session_sta_resume(app->session, now_ms());
        furi_mutex_release(app->mutex);
        close_csv(app);
        show(app, station ? ViewStaDetail : ViewDetail);
        return true;
    }
    case InputKeyLeft:
    case InputKeyRight:
        app->ui.sound = !app->ui.sound;
        app->cfg.sound = app->ui.sound;
        wrf_settings_save(&app->cfg);
        return true;
    case InputKeyOk:
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        rssi_filter_reset_peak(&app->session->filter);
        furi_mutex_release(app->mutex);
        return true;
    case InputKeyUp:
    case InputKeyDown:
        app->ui.track_graph = !app->ui.track_graph;
        return true;
    default:
        return false;
    }
}

static bool input_stations(App* app, const InputEvent* e) {
    UiState* ui = &app->ui;
    if(e->key == InputKeyBack) {
        if(e->type != InputTypeShort) return false;
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        session_sta_stop(app->session, now_ms());
        furi_mutex_release(app->mutex);
        show(app, ViewDetail);
        return true;
    }
    bool open = false;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    UiCtx x = {app->session, ui, now_ms()};
    uint16_t vis = view_sta_visible(&x);
    if(e->key == InputKeyUp || e->key == InputKeyDown) {
        step(&ui->sta_sel, vis, e->key == InputKeyDown);
        int i = view_sta_index(&x, ui->sta_sel);
        if(i >= 0) {
            memcpy(ui->sta_sel_mac, app->session->sta.e[i].mac, 6);
            ui->sta_sel_valid = true;
        }
    } else if((e->key == InputKeyLeft || e->key == InputKeyRight) && e->type == InputTypeShort) {
        ui->sta_only_likely = !ui->sta_only_likely;
        ui->sta_top = 0;
    } else if(e->key == InputKeyOk && e->type == InputTypeShort) {
        int i = view_sta_index(&x, ui->sta_sel);
        if(i >= 0) {
            memcpy(ui->sta_detail_mac, app->session->sta.e[i].mac, 6);
            ui->sta_detail_scroll = 0;
            open = true;
        }
    }
    furi_mutex_release(app->mutex);
    if(open) show(app, ViewStaDetail);
    return true;
}

static bool input_sta_detail(App* app, const InputEvent* e) {
    UiState* ui = &app->ui;
    if(e->key == InputKeyBack) {
        if(e->type != InputTypeShort) return false;
        show(app, ViewStations);
        return true;
    }
    if(e->key == InputKeyUp && ui->sta_detail_scroll > 0) ui->sta_detail_scroll--;
    else if(e->key == InputKeyDown && ui->sta_detail_scroll < STA_DETAIL_LINES - STA_DETAIL_VISIBLE)
        ui->sta_detail_scroll++;
    else if(e->key == InputKeyRight && e->type == InputTypeShort)
        dialog(app, "Evidence legend", VIEW_LEGEND_1, VIEW_LEGEND_2, VIEW_LEGEND_3);
    else if(e->key == InputKeyOk && e->type == InputTypeShort) {
        /* RSSI search for this station (stops the station overview while it runs) */
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        bool ok = session_track_station(app->session, ui->sta_detail_mac, now_ms());
        if(!ok) {
            if(!session_fast_mode_available(app->session))
                dialog(app, "Not available", "The station search needs", "the WRF firmware.", NULL);
            else
                dialog(app, "Board busy", "A scan is still running.", "Please wait a moment.", NULL);
        }
        furi_mutex_release(app->mutex);
        if(ok) {
            if(app->cfg.csv_log && !app->csv) {
                app->csv = wrf_csv_open(ui->sta_ssid, ui->sta_detail_mac);
                ui->csv_active = app->csv != NULL;
            }
            ui->track_graph = false;
            show(app, ViewTrack);
        }
    }
    return true;
}

static bool input_chan(App* app, const InputEvent* e) {
    if(e->type != InputTypeShort) return false;
    if(e->key == InputKeyLeft || e->key == InputKeyRight) {
        app->ui.chan_5g = !app->ui.chan_5g;
        return true;
    }
    if(e->key == InputKeyBack) {
        show(app, ViewMenu);
        return true;
    }
    return false;
}

static bool input_cb(InputEvent* e, void* ctx) {
    App* app = ctx;
    if(!is_press(e)) return false;
    /* an open dialog takes OK/Back first */
    if(app->ui.dlg_title) {
        if((e->key == InputKeyOk || e->key == InputKeyBack) && e->type == InputTypeShort) {
            furi_mutex_acquire(app->mutex, FuriWaitForever);
            app->ui.dlg_title = NULL;
            furi_mutex_release(app->mutex);
            redraw(app, app->current);
        }
        return true;
    }
    bool r;
    switch(app->current) {
    case ViewMenu:
        r = input_menu(app, e);
        break;
    case ViewScan:
        r = input_scan(app, e);
        break;
    case ViewList:
        r = input_list(app, e);
        break;
    case ViewDetail:
        r = input_detail(app, e);
        break;
    case ViewTrack:
        r = input_track(app, e);
        break;
    case ViewStations:
        r = input_stations(app, e);
        break;
    case ViewStaDetail:
        r = input_sta_detail(app, e);
        break;
    case ViewChan:
        r = input_chan(app, e);
        break;
    default:
        r = false;
        break;
    }
    redraw(app, app->current);
    return r;
}

/* ---------------- app lifecycle ---------------- */

static const char ABOUT_TEXT[] =
    "WiFi RSSI Finder " APP_VERSION "\n"
    "Independent app for the 5Ghost board (BW16). Not made by PINGEQUA.\n\n"
    "Functions: passive AP scan 2.4/5 GHz, channel map, RSSI search for ONE chosen AP or "
    "station, passive station overview for one AP.\n\n"
    "RSSI search: OK resets the peak, Up/Down shows the history, Left/Right switches the "
    "beep on or off. The beep gets higher and faster as the level rises. It follows the "
    "Flipper's volume setting.\n\n"
    "RSSI is NOT a distance: antenna position, body, walls, reflections and transmit power "
    "change the value. Watch the trend and the peak only.\n\n"
    "Stations: Networks > AP > OK (details) > Right (stations) > OK (details) > OK (search). "
    "Only header metadata (addresses, frame type) on the AP's channel. 'likely associated' "
    "means data traffic with this BSSID was seen. Whether a device is connected right now "
    "cannot be told passively. Quiet or sleeping devices are missing, MACs may be random. "
    "A station only gives values while it transmits. Needs WRF firmware 0.2.0 or later.\n\n"
    "In compat mode (original firmware) one value arrives about every 11 s (one LISTAP sweep).\n\n"
    "Sends only HELLO, LISTAP, STOP, PING (and RSSI_START/STOP, STA_START/STOP with the own "
    "firmware). No jamming, deauth or capture functions, no payload data.\n\n"
    "Use only on your own networks or with explicit permission.\n"
    "Data: /ext/apps_data/wifi_rssi_finder/";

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

    if(app->current == ViewScan && st == SessionApList) {
        app->ui.list_sel = 0;
        app->ui.list_top = 0;
        app->ui.sel_valid = false; /* new scan: start at the strongest AP */
        open_list(app);
        return;
    }
    redraw(app, app->current);
}

static View* make_view(App* app, ViewId id) {
    View* v = view_alloc();
    view_allocate_model(v, ViewModelTypeLockFree, sizeof(ViewCtx));
    with_view_model(
        v,
        ViewCtx * m,
        {
            m->app = app;
            m->id = id;
        },
        false);
    view_set_context(v, app);
    view_set_draw_callback(v, draw_cb);
    view_set_input_callback(v, input_cb);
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
    app->ui.sort = ApSortRssi;

    app->gui = furi_record_open(RECORD_GUI);
    app->vd = view_dispatcher_alloc();
    view_dispatcher_set_event_callback_context(app->vd, app);
    view_dispatcher_set_navigation_event_callback(app->vd, navigation_cb);
    view_dispatcher_set_tick_event_callback(app->vd, tick_cb, furi_ms_to_ticks(TICK_MS));

    for(ViewId id = ViewMenu; id <= ViewChan; id++) {
        app->views[id] = make_view(app, id);
        view_dispatcher_add_view(app->vd, id, app->views[id]);
    }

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

    app->notif = furi_record_open(RECORD_NOTIFICATION);
    /* keep the display lit while the app is open (finding an AP by ear/eye takes a while) */
    notification_message(app->notif, &sequence_display_backlight_enforce_on);
    app->beeper = furi_thread_alloc_ex("WrfBeep", 1024, beeper_thread, app);
    furi_thread_start(app->beeper);

    /* UART only while the app runs; closed in app_free on every exit path. */
    app->uart = uart_client_alloc(UART_CLIENT_BAUD, on_line, app);
    app->ui.uart_unavailable = (app->uart == NULL);
    if(app->uart) {
        furi_mutex_acquire(app->mutex, FuriWaitForever);
        session_probe(app->session, now_ms());
        furi_mutex_release(app->mutex);
    }
    return app;
}

static void app_free(App* app) {
    app->beeper_stop = true;
    furi_thread_join(app->beeper); /* finishes the current beep, at most ~60 ms */
    furi_thread_free(app->beeper);
    notification_message(app->notif, &sequence_display_backlight_enforce_auto); /* hand the backlight back */
    furi_record_close(RECORD_NOTIFICATION);

    /* stop the board first (STOP / RSSI_STOP / STA_STOP), then release the USART */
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

    for(ViewId id = ViewMenu; id < ViewCount; id++) view_dispatcher_remove_view(app->vd, id);
    for(ViewId id = ViewMenu; id <= ViewChan; id++) view_free(app->views[id]);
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
