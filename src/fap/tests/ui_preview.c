/*
 * Host UI preview + layout test for the FAP screens.
 *
 * Renders every view in its main states with MOCK data (SSIDs "Demo-...", station MACs
 * 02:53:49:4D:xx:xx = "SIM") through the real view code and the Flipper fonts, writes one
 * PBM per state into the output folder and fails if anything is drawn outside 128x64.
 * The images show the layout only; the values are invented and say nothing about hardware.
 *
 * Usage: ui_preview <out_dir>
 * SPDX-License-Identifier: MIT
 */
#include "../views.h"

#include <stdio.h>
#include <string.h>

static int g_fail = 0, g_n = 0;
extern char ui_fit_log[512];

typedef void (*ViewFn)(Canvas*, const UiCtx*);

static void shot(Canvas* c, const char* dir, const char* name, ViewFn fn, const UiCtx* x) {
    canvas_clear(c);
    ui_fit_log[0] = '\0';
    fn(c, x);
    view_dialog(c, x);
    char path[256];
    snprintf(path, sizeof(path), "%s/%s.pbm", dir, name);
    host_canvas_write_pbm(c, path);
    g_n++;
    if(ui_fit_log[0]) printf("  %-28s truncated: %s\n", name, ui_fit_log);
    if(host_canvas_offscreen(c)) {
        g_fail++;
        printf("FAIL %s: %lu pixels outside the screen\n", name, (unsigned long)host_canvas_offscreen(c));
    }
}

static void add_ap(Session* s, const char* ssid, uint8_t last, uint16_t ch, int16_t rssi, uint32_t sec, int8_t pmf) {
    WrfAp ap;
    memset(&ap, 0, sizeof(ap));
    uint8_t m[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, last};
    memcpy(ap.bssid, m, 6);
    snprintf(ap.ssid, sizeof(ap.ssid), "%s", ssid);
    ap.hidden = ssid[0] == '\0';
    ap.channel = ch;
    ap.rssi = rssi;
    ap.security = sec;
    ap.pmf = pmf;
    ap_table_upsert(&s->table, &ap, 1000);
}

static void add_sta(Session* s, uint8_t last, uint8_t flags, uint8_t lastev, int16_t rssi, uint32_t first_ago,
                    uint32_t last_ago, uint32_t frames, uint32_t now) {
    WrfSta st;
    memset(&st, 0, sizeof(st));
    uint8_t m[6] = {0x02, 0x53, 0x49, 0x4D, 0x00, last};
    memcpy(st.mac, m, 6);
    st.flags = flags;
    st.last = lastev;
    st.rssi = rssi;
    st.rssi_age_ms = last_ago;
    st.frames = frames;
    st.first_ago_ms = first_ago;
    st.last_ago_ms = last_ago;
    sta_table_upsert(&s->sta, &st, now);
}

static void nop_send(const char* cmd, void* ctx) {
    (void)cmd;
    (void)ctx;
}

int main(int argc, char** argv) {
    const char* dir = argc > 1 ? argv[1] : ".";
    Canvas* c = host_canvas_alloc();
    static Session s;
    static UiState ui;
    SessionConfig cfg;
    session_default_config(&cfg);
    session_init(&s, &cfg, nop_send, NULL, NULL);
    memset(&ui, 0, sizeof(ui));
    ui.sound = true;
    uint32_t now = 600000;
    UiCtx x = {&s, &ui, now};

    s.have_ident = true;
    snprintf(s.ident.brand, sizeof(s.ident.brand), "WRF");
    snprintf(s.ident.fw, sizeof(s.ident.fw), "0.2.0");
    s.ident.proto = 2;
    snprintf(s.ident.feat, sizeof(s.ident.feat), "listap,rssi_track,sta_scan");
    s.state = SessionIdle;

    /* menu */
    shot(c, dir, "01_menu", view_menu, &x);
    ui.menu_sel = 4;
    shot(c, dir, "01b_menu_scrolled", view_menu, &x);

    /* scan */
    s.state = SessionScanning;
    ui.scan_started = now - 4200;
    shot(c, dir, "02_scan", view_scan, &x);
    s.state = SessionError;
    snprintf(s.error, sizeof(s.error), "Timeout: no answer");
    shot(c, dir, "02b_scan_error", view_scan, &x);
    ui.uart_unavailable = true;
    shot(c, dir, "02c_usart_busy", view_scan, &x);
    ui.uart_unavailable = false;

    /* AP list */
    s.state = SessionApList;
    shot(c, dir, "03a_aps_empty", view_ap_list, &x);
    add_ap(&s, "Demo-Home", 1, 6, -48, 0x00400004u, 1);
    add_ap(&s, "Demo-Home-5G", 2, 149, -61, 0x00C00004u, 2);
    add_ap(&s, "Demo Very Long Network Name 32 B", 3, 36, -70, 0x00400004u, 0);
    add_ap(&s, "", 4, 11, -83, 0x00400004u, 0);
    add_ap(&s, "Demo-Guest", 5, 1, -90, 0, 0);
    ap_table_sort(&s.table, ApSortRssi);
    ui.list_sel = 1;
    shot(c, dir, "03_aps", view_ap_list, &x);
    ui.list_sel = 2;
    ui.sel_valid = false;
    shot(c, dir, "03b_aps_long_ssid", view_ap_list, &x);

    /* AP details */
    memcpy(ui.detail_bssid, s.table.e[1].ap.bssid, 6);
    shot(c, dir, "04_ap_detail", view_ap_detail, &x);
    s.ident.feat[0] = '\0';
    snprintf(s.ident.fw, sizeof(s.ident.fw), "0.1.0");
    shot(c, dir, "04b_ap_detail_old_fw", view_ap_detail, &x);
    snprintf(s.ident.feat, sizeof(s.ident.feat), "listap,rssi_track,sta_scan");
    snprintf(s.ident.fw, sizeof(s.ident.fw), "0.2.0");

    /* tracking */
    s.state = SessionTracking;
    s.mode = TrackModeFast;
    memcpy(s.target, s.table.e[1].ap.bssid, 6);
    s.target_channel = 149;
    snprintf(ui.target_ssid, sizeof(ui.target_ssid), "Demo-Home-5G");
    rssi_filter_init(&s.filter, 5, RssiModeMedian, 3);
    int16_t series[] = {-70, -69, -68, -66, -66, -64, RSSI_NONE, -63, -61, -60, -58, -57, -57, -55, -54};
    for(unsigned i = 0; i < sizeof(series) / sizeof(series[0]); i++)
        rssi_filter_add(&s.filter, series[i], now - 7000 + i * 500);
    shot(c, dir, "05_track", view_track, &x);
    ui.track_graph = true;
    shot(c, dir, "05b_track_graph", view_track, &x);
    ui.track_graph = false;
    x.now = now + 9000; /* no new value for 9 s */
    shot(c, dir, "05c_track_stale", view_track, &x);
    x.now = now;
    s.state = SessionError;
    snprintf(s.error, sizeof(s.error), "Board not responding");
    shot(c, dir, "05d_track_error", view_track, &x);

    /* stations */
    s.state = SessionStations;
    memcpy(s.sta_bssid, s.table.e[1].ap.bssid, 6);
    s.sta_channel = 149;
    snprintf(ui.sta_ssid, sizeof(ui.sta_ssid), "Demo-Home-5G");
    s.sta_run = StaRunWaiting;
    shot(c, dir, "06a_stations_waiting", view_stations, &x);
    s.sta_run = StaRunActive;
    s.sta_have_status = true;
    s.sta_status.elapsed_ms = 12000;
    s.sta_status.frames_bss = 341;
    s.sta_status.channel = 149;
    shot(c, dir, "06b_stations_empty", view_stations, &x);
    add_sta(&s, 1, WRF_STA_DATA_TX | WRF_STA_DATA_RX, WRF_STA_DATA_TX, -58, 11000, 300, 120, now);
    add_sta(&s, 2, WRF_STA_DATA_RX, WRF_STA_DATA_RX, WRF_RSSI_INVALID, 9000, 1200, 14, now);
    add_sta(&s, 3, WRF_STA_PROBE, WRF_STA_PROBE, -81, 8000, 8000, 2, now);
    add_sta(&s, 4, WRF_STA_ASSOC | WRF_STA_DATA_TX | WRF_STA_LEAVE, WRF_STA_LEAVE, -71, 10000, 4000, 33, now);
    add_sta(&s, 5, WRF_STA_AUTH | WRF_STA_ASSOC, WRF_STA_ASSOC, -66, 3000, 2500, 4, now);
    shot(c, dir, "06_stations", view_stations, &x);
    ui.sta_sel = 3;
    shot(c, dir, "06c_stations_scrolled", view_stations, &x);
    ui.sta_only_likely = true;
    ui.sta_sel_valid = false;
    shot(c, dir, "06d_stations_filter", view_stations, &x);
    ui.sta_only_likely = false;
    s.sta_run = StaRunNoResponse;
    shot(c, dir, "06e_stations_no_response", view_stations, &x);
    s.sta_run = StaRunActive;
    s.sta_status.full_drops = 3;
    shot(c, dir, "06f_stations_full", view_stations, &x);
    s.sta_status.full_drops = 0;

    /* station details */
    memcpy(ui.sta_detail_mac, s.sta.e[0].mac, 6);
    shot(c, dir, "07_sta_detail", view_sta_detail, &x);
    ui.sta_detail_scroll = 4;
    shot(c, dir, "07b_sta_detail_scrolled", view_sta_detail, &x);
    memcpy(ui.sta_detail_mac, s.sta.e[1].mac, 6);
    ui.sta_detail_scroll = 2;
    shot(c, dir, "07c_sta_detail_no_rssi", view_sta_detail, &x);
    ui.sta_detail_scroll = 0;
    ui.dlg_title = "Evidence legend";
    ui.dlg_l1 = VIEW_LEGEND_1;
    ui.dlg_l2 = VIEW_LEGEND_2;
    ui.dlg_l3 = VIEW_LEGEND_3;
    shot(c, dir, "08_dialog_legend", view_sta_detail, &x);
    ui.dlg_title = NULL;

    /* RSSI search for a station (started from the station details) */
    s.sta_valid = true;
    s.state = SessionTracking;
    s.mode = TrackModeFast;
    memcpy(s.target, s.sta.e[0].mac, 6);
    s.target_is_station = true;
    s.target_channel = 149;
    rssi_filter_init(&s.filter, 5, RssiModeMedian, 3);
    int16_t st_series[] = {-66, RSSI_NONE, RSSI_NONE, -64, -63, RSSI_NONE, -61, -60, RSSI_NONE, -58};
    for(unsigned i = 0; i < sizeof(st_series) / sizeof(st_series[0]); i++)
        rssi_filter_add(&s.filter, st_series[i], now - 5000 + i * 500);
    shot(c, dir, "10_track_station", view_track, &x);
    ui.sound = false;
    shot(c, dir, "10b_track_station_muted", view_track, &x);
    ui.sound = true;
    x.now = now + 12000; /* station silent for 12 s */
    shot(c, dir, "10c_track_station_silent", view_track, &x);
    x.now = now;
    ui.track_graph = true;
    shot(c, dir, "10d_track_station_graph", view_track, &x);
    ui.track_graph = false;
    s.target_is_station = false;

    /* channels */
    s.state = SessionApList;
    shot(c, dir, "09_channels_24", view_channels, &x);
    ui.chan_5g = true;
    shot(c, dir, "09b_channels_5", view_channels, &x);

    host_canvas_free(c);
    printf("%d screens, %d with layout errors\n", g_n, g_fail);
    return g_fail ? 1 : 0;
}
