/*
 * WiFi RSSI Finder – screen renderers. One function per UI state (docs/UI.md).
 *
 * Each renderer reads the session (data logic) and the UI state (selection, scroll) and draws.
 * They never send commands and never wait; the caller holds the app mutex while drawing.
 * Selection is kept by MAC/BSSID, so live updates and re-sorting do not move the cursor.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "session.h"
#include "ui.h"

#define APP_VERSION "0.4.0"

typedef enum {
    MenuScan = 0,
    MenuList,
    MenuChan,
    MenuInfo,
    MenuSettings,
    MenuAbout,
    MenuCount,
} MenuItem;

typedef struct {
    /* main menu */
    uint16_t menu_sel;
    uint16_t menu_top;
    /* AP list */
    uint16_t list_sel;
    uint16_t list_top;
    uint8_t sel_bssid[6];
    bool sel_valid;
    ApSort sort;
    /* AP details (popup) */
    uint8_t detail_bssid[6];
    /* tracking */
    bool track_graph;
    char target_ssid[WRF_SSID_BUF + 4];
    /* stations */
    uint16_t sta_sel;
    uint16_t sta_top;
    uint8_t sta_sel_mac[6];
    bool sta_sel_valid;
    bool sta_only_likely; /* filter: only "likely associated" */
    uint16_t sta_detail_scroll;
    uint8_t sta_detail_mac[6];
    char sta_ssid[WRF_SSID_BUF + 4];
    /* channel map */
    bool chan_5g;
    /* scan */
    uint32_t scan_started;
    /* app wide facts, only real values */
    bool uart_unavailable;
    bool csv_active;
    bool sound; /* beep during the RSSI search (setting, toggled with Left/Right) */
    /* one-shot dialog over the current view (NULL = none) */
    const char* dlg_title;
    const char* dlg_l1;
    const char* dlg_l2;
    const char* dlg_l3;
} UiState;

typedef struct {
    const Session* s;
    UiState* ui;
    uint32_t now;
} UiCtx;

/* Board indicator for the status bar: "WRF 0.2.0", "5GHOST 2.9.0", "probing", "no IDENT", "USART busy". */
void view_board_label(const UiCtx* x, char* out, size_t size);
/* Short title for a station target: "STA 4D:00:01" (last three bytes; the full MAC is shown below). */
void view_station_title(const uint8_t mac[6], char* out, size_t size);
/* "SSID" or "<hidden>" */
void view_ssid(const WrfAp* ap, char* out, size_t size);
/* Age as "3s", "12s", "4min", "2h". */
void view_age(uint32_t ms, char* out, size_t size);
/* Station list filtered view: number of visible rows and table index of visible row i. */
uint16_t view_sta_visible(const UiCtx* x);
int view_sta_index(const UiCtx* x, uint16_t visible_row);
/* AP table index of the AP shown in the detail popup, -1 if gone. */
int view_detail_index(const UiCtx* x);

void view_menu(Canvas* c, const UiCtx* x);
void view_scan(Canvas* c, const UiCtx* x);
void view_ap_list(Canvas* c, const UiCtx* x);
void view_ap_detail(Canvas* c, const UiCtx* x);
void view_track(Canvas* c, const UiCtx* x);
void view_stations(Canvas* c, const UiCtx* x);
void view_sta_detail(Canvas* c, const UiCtx* x);
void view_channels(Canvas* c, const UiCtx* x);
/* draws ui->dlg_* if set; call last */
void view_dialog(Canvas* c, const UiCtx* x);

/* legend of the evidence letters (dialog in the station details) */
#define VIEW_LEGEND_1 "D data to AP  R from AP"
#define VIEW_LEGEND_2 "A assoc  U auth"
#define VIEW_LEGEND_3 "P probe only  L leave"

/* number of detail lines in the station detail view (for scrolling) */
#define STA_DETAIL_LINES   10
#define STA_DETAIL_VISIBLE 4
