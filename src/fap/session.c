/*
 * WiFi RSSI Finder – board session state machine. See session.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "session.h"

#include <stdio.h>
#include <string.h>

#define KEEP_SCANS 3u /* APs unseen for this many sweeps drop out of the list */

void session_default_config(SessionConfig* c) {
    memset(c, 0, sizeof(*c));
    c->probe_interval_ms = 400;
    c->probe_timeout_ms = 2400; /* original app: ~2.4 s no-module fallback */
    c->sweep_timeout_ms = 25000; /* original app: 50 x 500 ms per LISTAP round */
    c->track_interval_ms = 0; /* LISTAP itself already takes ~10.6 s */
    c->fast_watchdog_ms = 3000;
    c->fast_keepalive_ms = 10000;
    c->sta_timeout_ms = 4000; /* firmware reports once per second */
    c->max_timeouts = 3;
    c->filter_window = 5;
    c->filter_mode = RssiModeMedian;
    c->trend_hysteresis_db = 3;
    c->scan_three_rounds = false;
    c->allow_fast_mode = true;
}

void session_init(Session* s, const SessionConfig* cfg, SessionSendFn send, SessionSampleFn on_sample, void* ctx) {
    memset(s, 0, sizeof(*s));
    s->cfg = *cfg;
    s->send = send;
    s->on_sample = on_sample;
    s->ctx = ctx;
    s->state = SessionIdle;
    ap_table_clear(&s->table);
    rssi_filter_init(&s->filter, cfg->filter_window, cfg->filter_mode, cfg->trend_hysteresis_db);
}

static void tx(Session* s, const char* cmd) {
    if(s->send) s->send(cmd, s->ctx);
}

static void set_error(Session* s, const char* msg) {
    if(msg != s->error) snprintf(s->error, sizeof(s->error), "%s", msg);
    s->state = SessionError;
}

static void send_listap(Session* s, uint32_t now) {
    ap_table_begin_scan(&s->table);
    s->scan_aps = 0;
    s->sweep_in_flight = true;
    s->sweep_started_ms = now;
    tx(s, s->cfg.scan_three_rounds ? "LISTAP 3\n" : "LISTAP\n");
}

static void record(Session* s, int16_t raw, uint32_t now) {
    rssi_filter_add(&s->filter, raw, now);
    if(s->on_sample) s->on_sample(s->target, s->target_channel, raw, now, s->ctx);
}

/* Our own wrf/2 firmware: proto>=2 and comma-separated feature words. */
static bool fw_wrf_rssi(const Session* s) {
    return s->have_ident && s->ident.proto >= 2 && wrf_ident_has_feat(&s->ident, "rssi_track");
}
static bool fw_wrf_sta(const Session* s) {
    return s->have_ident && s->ident.proto >= 2 && wrf_ident_has_feat(&s->ident, "sta_scan");
}
/* Official 5Ghost firmware: single-letter caps, no wrf/2 feat words (proto 1 or absent). */
static bool fw_official(const Session* s) {
    return s->have_ident && s->ident.caps[0] != '\0' && s->ident.feat[0] == '\0';
}
/* Official firmware with the Signal Radar capability ('R'): per-target RSSI via RADAR. */
static bool fw_radar(const Session* s) {
    return fw_official(s) && wrf_ident_has_cap(&s->ident, 'R');
}

bool session_fast_mode_available(const Session* s) {
    return fw_wrf_rssi(s) || fw_radar(s);
}

const char* session_rssi_backend_name(const Session* s) {
    if(fw_wrf_rssi(s)) return "fast (RSSI_START)";
    if(fw_radar(s)) return "radar (RADAR)";
    return "compat (LISTAP)";
}

bool session_sta_available(const Session* s) {
    /* Official firmware: the one-shot STASCAN client list ships with the Signal Radar
     * generation (cap 'R', firmware >= 3.0.0). Older official firmware (e.g. 2.9.0) is
     * left without the station overview, as before. */
    return fw_wrf_sta(s) || fw_radar(s);
}

static StaStartResult sta_begin(Session* s, const uint8_t bssid[6], uint16_t channel, bool clear, uint32_t now) {
    if(!session_sta_available(s)) return StaStartUnsupported;
    if(s->state != SessionApList && s->state != SessionIdle) return StaStartInvalid;
    if(s->sweep_in_flight) return StaStartBusy;
    bool stock = !fw_wrf_sta(s); /* official firmware: one-shot STASCAN instead of STA_START */
    char cmd[48];
    if(stock) {
        if(!wrf_cmd_stascan(cmd, sizeof(cmd), bssid, channel)) return StaStartInvalid;
    } else if(!wrf_cmd_sta_start(cmd, sizeof(cmd), bssid, channel)) {
        return StaStartInvalid;
    }
    s->sta_stock = stock;
    memmove(s->sta_bssid, bssid, 6);
    s->sta_channel = channel;
    s->sta_valid = true;
    if(clear) sta_table_clear(&s->sta);
    memset(&s->sta_status, 0, sizeof(s->sta_status));
    memmove(s->sta_status.bssid, bssid, 6);
    s->sta_status.channel = channel;
    s->sta_have_status = false;
    s->sta_run = StaRunWaiting;
    s->sta_started_ms = now;
    s->sta_status_ms = now;
    s->sta_ping_ms = now;
    s->sta_bad_lines = 0;
    s->error[0] = '\0';
    s->state = SessionStations;
    tx(s, cmd);
    return StaStartOk;
}

StaStartResult session_sta_start(Session* s, uint16_t idx, uint32_t now) {
    if(!session_sta_available(s)) return StaStartUnsupported;
    if(idx >= s->table.count) return StaStartInvalid;
    const WrfAp* ap = &s->table.e[idx].ap;
    return sta_begin(s, ap->bssid, ap->channel, true, now);
}

StaStartResult session_sta_resume(Session* s, uint32_t now) {
    if(!s->sta_valid) return StaStartInvalid;
    return sta_begin(s, s->sta_bssid, s->sta_channel, false, now);
}

bool session_track_station(Session* s, const uint8_t mac[6], uint32_t now) {
    if(!s->sta_valid || !session_fast_mode_available(s) || s->sweep_in_flight) return false;
    if(s->state != SessionStations && s->state != SessionApList) return false;
    bool radar = !fw_wrf_rssi(s); /* official firmware: RADAR S, else our RSSI_START */
    char cmd[48];
    if(radar) {
        if(!wrf_cmd_radar(cmd, sizeof(cmd), 'S', mac, s->sta_channel)) return false;
    } else if(!wrf_cmd_rssi_start(cmd, sizeof(cmd), mac, s->sta_channel)) {
        return false;
    }
    memcpy(s->target, mac, 6);
    s->target_channel = s->sta_channel;
    s->target_set = true;
    s->target_is_station = true;
    rssi_filter_init(&s->filter, s->cfg.filter_window, s->cfg.filter_mode, s->cfg.trend_hysteresis_db);
    /* a fresh value from the station overview is a valid first measurement */
    int i = sta_table_find(&s->sta, mac);
    if(i >= 0 && sta_rssi_fresh(&s->sta.e[i], now)) record(s, s->sta.e[i].rssi, s->sta.e[i].rssi_ms);
    s->consecutive_timeouts = 0;
    s->error[0] = '\0';
    s->state = SessionTracking; /* the firmware leaves the station mode itself (STAS:END is ignored) */
    s->mode = radar ? TrackModeRadar : TrackModeFast;
    s->fast_last_ms = now;
    s->fast_ping_ms = now;
    tx(s, cmd);
    return true;
}

void session_sta_stop(Session* s, uint32_t now) {
    (void)now;
    if(s->state != SessionStations) return;
    /* STASCAN is one-shot; STOP ends any lingering scan on the official firmware. */
    tx(s, s->sta_stock ? "STOP\n" : "STA_STOP\n");
    s->state = SessionApList;
}

void session_probe(Session* s, uint32_t now) {
    s->have_ident = false;
    memset(&s->ident, 0, sizeof(s->ident));
    s->state = SessionProbing;
    s->probe_started_ms = now;
    s->probe_last_ms = now;
    tx(s, "HELLO\n");
}

void session_start_scan(Session* s, uint32_t now) {
    if(s->state == SessionTracking) return; /* GUI must stop tracking first */
    s->error[0] = '\0';
    s->consecutive_timeouts = 0;
    s->state = SessionScanning;
    /* A sweep that is still running (e.g. left over from tracking) is a valid
     * LISTAP sweep too: wait for it instead of sending a second command. */
    if(!s->sweep_in_flight) send_listap(s, now);
}

bool session_track(Session* s, uint16_t idx, uint32_t now) {
    if(idx >= s->table.count) return false;
    if(s->state != SessionApList && s->state != SessionIdle) return false;
    const WrfAp* ap = &s->table.e[idx].ap;
    memcpy(s->target, ap->bssid, 6);
    s->target_channel = ap->channel;
    s->target_set = true;
    s->target_is_station = false;
    rssi_filter_init(&s->filter, s->cfg.filter_window, s->cfg.filter_mode, s->cfg.trend_hysteresis_db);
    /* The AP's RSSI from the list scan is a valid first measurement. */
    if(ap->rssi != WRF_RSSI_INVALID) record(s, ap->rssi, s->table.e[idx].last_seen_ms);
    s->consecutive_timeouts = 0;
    s->state = SessionTracking;
    s->error[0] = '\0';

    if(s->cfg.allow_fast_mode && session_fast_mode_available(s) && !s->sweep_in_flight) {
        char cmd[48];
        bool radar = !fw_wrf_rssi(s); /* official firmware: RADAR W, else our RSSI_START */
        bool built = radar ? (wrf_cmd_radar(cmd, sizeof(cmd), 'W', s->target, s->target_channel) != 0) :
                             (wrf_cmd_rssi_start(cmd, sizeof(cmd), s->target, s->target_channel) != 0);
        if(built) {
            s->mode = radar ? TrackModeRadar : TrackModeFast;
            s->fast_last_ms = now;
            s->fast_ping_ms = now;
            tx(s, cmd);
            return true;
        }
    }
    s->mode = TrackModeCompat;
    s->next_sweep_ms = now; /* start immediately, or once the running sweep ends */
    if(!s->sweep_in_flight) send_listap(s, now);
    return true;
}

void session_stop(Session* s, uint32_t now) {
    if(s->state == SessionStations) {
        session_sta_stop(s, now);
        return;
    }
    if(s->state == SessionTracking && s->mode == TrackModeFast) {
        s->mode = TrackModeCompat; /* first: the RSSI:END reply must not restart a station stream */
        tx(s, "RSSI_STOP\n");
    } else if(s->state == SessionTracking && s->mode == TrackModeRadar) {
        s->mode = TrackModeCompat;
        tx(s, "STOP\n"); /* official firmware ends the RADAR stream on STOP */
    }
    if(s->state == SessionTracking || s->state == SessionScanning) {
        s->state = s->sweep_in_flight ? SessionStopping : SessionApList;
    } else if(s->state == SessionError) {
        s->state = s->table.count ? SessionApList : SessionIdle;
    }
}

void session_shutdown(Session* s) {
    if(s->state == SessionTracking && s->mode == TrackModeFast) tx(s, "RSSI_STOP\n");
    if(s->state == SessionStations && !s->sta_stock) tx(s, "STA_STOP\n");
    /* STOP is the documented "end current operation" command of the original firmware. */
    tx(s, "STOP\n");
    s->sweep_in_flight = false;
    s->state = SessionIdle;
}

static void sweep_finished(Session* s, uint32_t now, bool ok) {
    s->sweep_in_flight = false;
    if(ok) {
        s->sweeps_done++;
        s->consecutive_timeouts = 0;
        ap_table_expire(&s->table, KEEP_SCANS);
    }
    switch(s->state) {
    case SessionScanning:
        if(ok) {
            s->state = SessionApList;
        } else if(s->table.count) {
            s->state = SessionApList; /* keep older results, show error text */
        } else {
            set_error(s, s->error[0] ? s->error : "Scan failed");
        }
        break;
    case SessionTracking:
        if(s->mode == TrackModeCompat) {
            int i = ok ? ap_table_find(&s->table, s->target) : -1;
            if(i >= 0 && s->table.e[i].last_seen_scan == s->table.scan_no &&
               s->table.e[i].ap.rssi != WRF_RSSI_INVALID) {
                s->target_channel = s->table.e[i].ap.channel;
                record(s, s->table.e[i].ap.rssi, now);
            } else {
                record(s, RSSI_NONE, now);
            }
            s->next_sweep_ms = now + s->cfg.track_interval_ms;
        }
        break;
    case SessionStopping:
        s->state = SessionApList;
        break;
    default:
        break;
    }
}

void session_on_line(Session* s, const char* line, uint32_t now) {
    WrfLine l;
    switch(wrf_parse_line(line, &l)) {
    case WrfLineIdent:
        s->ident = l.u.ident;
        s->have_ident = true;
        if(s->state == SessionProbing) s->state = SessionIdle;
        break;
    case WrfLineAp:
        if(!s->sweep_in_flight) {
            s->unknown_lines++;
            break;
        }
        if(ap_table_upsert(&s->table, &l.u.ap, now) >= 0) s->scan_aps++;
        break;
    case WrfLineScanOk:
        if(s->sweep_in_flight) sweep_finished(s, now, true);
        break;
    case WrfLineScanErr:
        snprintf(s->last_fw_error, sizeof(s->last_fw_error), "SCAN:ERR%.38s", l.u.error);
        snprintf(s->error, sizeof(s->error), "Board: scan error");
        if(s->sweep_in_flight) sweep_finished(s, now, false);
        break;
    case WrfLineRssi:
        if(s->state == SessionTracking && s->mode == TrackModeFast &&
           memcmp(l.u.rssi.bssid, s->target, 6) == 0) {
            s->target_channel = l.u.rssi.channel;
            s->fast_last_ms = now;
            record(s, l.u.rssi.rssi, now);
        }
        break;
    case WrfLineRssiEnd:
        if(s->state == SessionTracking && s->mode == TrackModeFast) {
            if(s->target_is_station) {
                /* a station cannot be found by LISTAP sweeps: start the stream again */
                char cmd[48];
                if(wrf_cmd_rssi_start(cmd, sizeof(cmd), s->target, s->target_channel)) tx(s, cmd);
            } else {
                /* firmware ended the stream: continue with sweeps */
                s->mode = TrackModeCompat;
                s->next_sweep_ms = now;
            }
        }
        break;
    case WrfLineStaStatus:
        if(s->state == SessionStations && memcmp(l.u.sta_status.bssid, s->sta_bssid, 6) == 0 &&
           s->sta_run != StaRunEnded && s->sta_run != StaRunRejected) {
            s->sta_status = l.u.sta_status;
            s->sta_have_status = true;
            s->sta_status_ms = now;
            s->sta_run = StaRunActive;
        }
        break;
    case WrfLineSta:
        if(s->state == SessionStations && s->sta_have_status) sta_table_upsert(&s->sta, &l.u.sta, now);
        break;
    case WrfLineStaEnd:
        if(s->state == SessionStations) s->sta_run = StaRunEnded;
        break;
    case WrfLineRadar:
        /* official firmware RADAR stream: the line carries no MAC, it belongs to the
         * current target. rssi is WRF_RSSI_INVALID (== RSSI_NONE) on a silent period. */
        if(s->state == SessionTracking && s->mode == TrackModeRadar) {
            s->fast_last_ms = now;
            record(s, l.u.radar.rssi, now);
        }
        break;
    case WrfLineStaScan:
        /* official firmware STASCAN row: one client of the selected AP. */
        if(s->state == SessionStations && s->sta_stock) {
            WrfSta ws;
            memset(&ws, 0, sizeof(ws));
            memcpy(ws.mac, l.u.sta_scan.mac, 6);
            ws.flags = WRF_STA_DATA_TX; /* STASCAN lists stations attributed to this BSSID */
            ws.last = WRF_STA_DATA_TX;
            ws.rssi = l.u.sta_scan.rssi;
            ws.frames = l.u.sta_scan.frames;
            sta_table_upsert(&s->sta, &ws, now);
            s->sta_run = StaRunActive;
            s->sta_have_status = true;
            s->sta_status_ms = now;
            s->sta_status.stations = s->sta.count;
            s->sta_status.elapsed_ms = now - s->sta_started_ms;
        }
        break;
    case WrfLineStaScanOk:
        /* STASCAN finished: the one-shot client list is complete. */
        if(s->state == SessionStations && s->sta_stock) {
            s->sta_run = StaRunEnded;
            s->sta_status.elapsed_ms = now - s->sta_started_ms;
        }
        break;
    case WrfLineError:
        snprintf(s->last_fw_error, sizeof(s->last_fw_error), "%s", l.u.error);
        if(s->state == SessionStations && strncmp(l.u.error, "STA_START:", 10) == 0) s->sta_run = StaRunRejected;
        if(s->state == SessionStations && s->sta_stock &&
           (strncmp(l.u.error, "STASCAN:", 8) == 0 || strncmp(l.u.error, "UNKNOWN", 7) == 0))
            s->sta_run = StaRunRejected;
        if(s->state == SessionTracking && (s->mode == TrackModeFast || s->mode == TrackModeRadar)) {
            if(s->target_is_station) {
                set_error(s, "Board rejected the search");
            } else {
                s->mode = TrackModeCompat; /* RSSI_START / RADAR rejected: fall back to sweeps */
                s->next_sweep_ms = now;
            }
        }
        break;
    case WrfLineMalformed:
        s->malformed_lines++;
        if(s->state == SessionStations && (strncmp(line, "STA2:", 5) == 0 || strncmp(line, "STAS:", 5) == 0 ||
                                           (s->sta_stock && strncmp(line, "STA:", 4) == 0)))
            s->sta_bad_lines++;
        break;
    case WrfLineApExt:
    case WrfLinePong:
    case WrfLineUnknown:
    default:
        s->unknown_lines++;
        break;
    }
}

void session_tick(Session* s, uint32_t now) {
    if(s->state == SessionProbing) {
        if(now - s->probe_started_ms >= s->cfg.probe_timeout_ms) {
            s->state = SessionIdle; /* no IDENT: continue in compat mode */
        } else if(now - s->probe_last_ms >= s->cfg.probe_interval_ms) {
            s->probe_last_ms = now;
            tx(s, "HELLO\n");
        }
        return;
    }

    if(s->sweep_in_flight && now - s->sweep_started_ms >= s->cfg.sweep_timeout_ms *
                                                             (s->cfg.scan_three_rounds ? 3u : 1u)) {
        s->consecutive_timeouts++;
        snprintf(s->error, sizeof(s->error), "Timeout: no answer");
        if(s->state == SessionTracking && s->consecutive_timeouts >= s->cfg.max_timeouts) {
            s->sweep_in_flight = false;
            record(s, RSSI_NONE, now);
            set_error(s, "Board not responding");
            return;
        }
        sweep_finished(s, now, false);
    }

    if(s->state == SessionStations) {
        sta_table_expire(&s->sta, now);
        if(s->sta_stock) {
            /* STASCAN is one-shot: only wait for the first row, then the list is final.
             * No STAS: keep-alive, no per-second status, so skip the "no response" timeout
             * once rows have arrived. */
            if(s->sta_run == StaRunWaiting && now - s->sta_status_ms >= s->cfg.sweep_timeout_ms) {
                s->sta_run = StaRunNoResponse;
            }
            return;
        }
        if((s->sta_run == StaRunActive || s->sta_run == StaRunWaiting || s->sta_run == StaRunNoResponse) &&
           now - s->sta_status_ms >= s->cfg.sta_timeout_ms) {
            s->sta_run = StaRunNoResponse;
        }
        if(s->sta_run != StaRunEnded && s->sta_run != StaRunRejected && now - s->sta_ping_ms >= s->cfg.fast_keepalive_ms) {
            s->sta_ping_ms = now; /* firmware ends the observation after 60 s without any command */
            tx(s, "PING\n");
        }
        return;
    }

    if(s->state == SessionTracking) {
        if(s->mode == TrackModeCompat) {
            if(!s->sweep_in_flight && (int32_t)(now - s->next_sweep_ms) >= 0) send_listap(s, now);
        } else {
            if(now - s->fast_last_ms >= s->cfg.fast_watchdog_ms) {
                s->fast_last_ms = now;
                record(s, RSSI_NONE, now);
            }
            /* Only our own firmware needs a PING keep-alive. The official firmware streams
             * RADAR continuously until STOP and may not implement PING. */
            if(s->mode == TrackModeFast && now - s->fast_ping_ms >= s->cfg.fast_keepalive_ms) {
                s->fast_ping_ms = now;
                tx(s, "PING\n");
            }
        }
    }
}

void session_set_interval(Session* s, uint32_t interval_ms) {
    s->cfg.track_interval_ms = interval_ms;
}

void session_set_filter(Session* s, uint8_t window, RssiMode mode) {
    s->cfg.filter_window = window;
    s->cfg.filter_mode = mode;
    /* re-init keeps nothing; only allowed outside tracking by the GUI */
    if(s->state != SessionTracking) rssi_filter_init(&s->filter, window, mode, s->cfg.trend_hysteresis_db);
}

const char* session_state_name(SessionState st) {
    switch(st) {
    case SessionIdle:
        return "IDLE";
    case SessionProbing:
        return "PROBING";
    case SessionScanning:
        return "SCANNING";
    case SessionApList:
        return "AP_LIST";
    case SessionTracking:
        return "TRACKING";
    case SessionStopping:
        return "STOPPING";
    case SessionError:
        return "ERROR";
    case SessionStations:
        return "STATIONS";
    }
    return "?";
}
