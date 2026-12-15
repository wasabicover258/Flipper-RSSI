/*
 * WRF firmware – main state machine. See app_main.h.
 * SPDX-License-Identifier: MIT
 */
#include "app_main.h"

#include <string.h>

static void out(FwApp* a, const char* line) {
    if(a->emit) a->emit(line, a->ctx);
}

static void err(FwApp* a, const char* verb, const char* code) {
    char b[64];
    if(fw_fmt_err(b, sizeof(b), verb, code)) out(a, b);
}

static void stop_all(FwApp* a) {
    if(a->state == FwStateScanning) wifi_scan_abort();
    if(a->state == FwStateTracking) wifi_rssi_stop();
    if(a->state == FwStateStations) wifi_sta_stop();
    a->state = FwStateIdle;
}

/* Leave tracking or station mode before another receive mode starts. */
static void leave_rx_modes(FwApp* a) {
    if(a->state == FwStateTracking) wifi_rssi_stop();
    if(a->state == FwStateStations) {
        wifi_sta_stop();
        out(a, "STAS:END\n");
    }
    if(a->state != FwStateScanning) a->state = FwStateIdle;
}

void fw_app_init(FwApp* a, FwEmitFn emit, void* ctx) {
    memset(a, 0, sizeof(*a));
    fw_line_init(&a->lb);
    a->emit = emit;
    a->ctx = ctx;
    a->state = FwStateIdle;
}

void fw_app_rx_byte(FwApp* a, uint8_t b, uint32_t now) {
    if(fw_line_feed(&a->lb, b)) fw_app_handle_line(a, a->lb.buf, now);
}

void fw_app_handle_line(FwApp* a, const char* line, uint32_t now) {
    FwCommand c = fw_parse_command(line);
    char b[FW_OUT_LINE_MAX];
    a->track_last_cmd_ms = now; /* any line (e.g. PING) keeps a tracking stream alive */
    switch(c.type) {
    case FwCmdNone:
        break;
    case FwCmdHello:
        if(fw_fmt_ident(b, sizeof(b))) out(a, b);
        break;
    case FwCmdCaps:
        if(fw_fmt_caps(b, sizeof(b))) out(a, b);
        break;
    case FwCmdPing:
        out(a, "PONG\n");
        break;
    case FwCmdStop:
        stop_all(a);
        break;
    case FwCmdListAp:
        if(a->state != FwStateIdle) {
            err(a, "LISTAP", "busy");
        } else if(!wifi_scan_start(c.rounds)) {
            out(a, "SCAN:ERR\n");
        } else {
            a->state = FwStateScanning;
            a->scan_started_ms = now;
        }
        break;
    case FwCmdRssiStart:
        if(a->state == FwStateScanning) {
            err(a, "RSSI_START", "busy");
            break;
        }
        leave_rx_modes(a);
        if(!wifi_rssi_start(c.bssid, c.channel)) {
            a->state = FwStateIdle;
            err(a, "RSSI_START", "radio");
            break;
        }
        memcpy(a->track_bssid, c.bssid, 6);
        a->track_channel = c.channel;
        a->track_last_emit_ms = now;
        a->track_last_cmd_ms = now;
        a->state = FwStateTracking;
        break;
    case FwCmdRssiStop:
        if(a->state == FwStateTracking) {
            wifi_rssi_stop();
            a->state = FwStateIdle;
            out(a, "RSSI:END\n");
        }
        break;
    case FwCmdStaStart:
        if(a->state == FwStateScanning) {
            err(a, "STA_START", "busy");
            break;
        }
        leave_rx_modes(a);
        if(!wifi_sta_start(c.bssid, c.channel)) {
            a->state = FwStateIdle;
            err(a, "STA_START", "radio");
            break;
        }
        memcpy(a->track_bssid, c.bssid, 6);
        a->track_channel = c.channel;
        a->sta_started_ms = now;
        a->sta_last_emit_ms = now;
        a->track_last_cmd_ms = now;
        a->state = FwStateStations;
        break;
    case FwCmdStaStop:
        if(a->state == FwStateStations) {
            wifi_sta_stop();
            a->state = FwStateIdle;
            out(a, "STAS:END\n");
        }
        break;
    case FwCmdBadArgs:
        err(a, "CMD", "args");
        break;
    case FwCmdUnknown:
    default:
        out(a, "ERR:UNKNOWN\n");
        break;
    }
}

void fw_app_poll(FwApp* a, uint32_t now) {
    char b[FW_OUT_LINE_MAX];
    if(a->state == FwStateScanning) {
        uint16_t count = 0;
        WifiPollResult r = wifi_scan_poll(&count);
        if(r == WifiPollDone) {
            if(count > FW_MAX_APS) count = FW_MAX_APS;
            for(uint16_t i = 0; i < count; i++) {
                WifiApRecord rec;
                if(wifi_scan_get(i, &rec) && fw_fmt_ap(b, sizeof(b), i, &rec)) out(a, b);
            }
            out(a, "SCAN:OK\n");
            a->state = FwStateIdle;
        } else if(r == WifiPollError) {
            out(a, "SCAN:ERR\n");
            a->state = FwStateIdle;
        } else if(now - a->scan_started_ms >= FW_SCAN_TIMEOUT_MS) {
            wifi_scan_abort();
            out(a, "SCAN:ERR timeout\n");
            a->state = FwStateIdle;
        }
    } else if(a->state == FwStateStations) {
        if(now - a->track_last_cmd_ms >= FW_RSSI_MAX_IDLE_MS) {
            wifi_sta_stop(); /* same safety rule as tracking */
            a->state = FwStateIdle;
            out(a, "STAS:END\n");
            return;
        }
        if(now - a->sta_last_emit_ms >= FW_STA_PERIOD_MS) {
            a->sta_last_emit_ms = now;
            if(!wifi_sta_snapshot(&a->sta_snap, now)) return;
            if(fw_fmt_sta_status(b, sizeof(b), &a->sta_snap, a->track_channel, now - a->sta_started_ms)) out(a, b);
            for(uint16_t i = 0; i < a->sta_snap.count; i++) {
                const StaEntry* e = &a->sta_snap.e[i];
                if(e->dirty && fw_fmt_sta(b, sizeof(b), e, now)) out(a, b);
            }
        }
    } else if(a->state == FwStateTracking) {
        if(now - a->track_last_cmd_ms >= FW_RSSI_MAX_IDLE_MS) {
            /* safety: never stream forever if the Flipper app vanished */
            wifi_rssi_stop();
            a->state = FwStateIdle;
            out(a, "RSSI:END\n");
            return;
        }
        if(now - a->track_last_emit_ms >= FW_RSSI_PERIOD_MS) {
            int16_t rssi = 0;
            bool ok = wifi_rssi_read(&rssi);
            if(fw_fmt_rssi(b, sizeof(b), a->track_bssid, a->track_channel, ok, rssi, now)) out(a, b);
            a->track_last_emit_ms = now;
        }
    }
}
