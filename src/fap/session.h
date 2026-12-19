/*
 * WiFi RSSI Finder – board session state machine (pure C11, single-threaded).
 *
 * IDLE -> PROBING -> SCANNING -> AP_LIST -> TRACKING -> (STOPPING) -> AP_LIST
 *                                   AP_LIST -> STATIONS -> AP_LIST
 *                                   STATIONS -> TRACKING (one station) -> AP_LIST -> STATIONS (resume)
 *                                   any -> ERROR
 *
 * The session never sends a command while a sweep is still running on the board
 * (one command in flight at a time). The GUI layer feeds received lines and a
 * periodic tick; the session emits commands through the send callback.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "ap_table.h"
#include "protocol.h"
#include "rssi_filter.h"
#include "sta_table.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SessionIdle = 0,
    SessionProbing,
    SessionScanning,
    SessionApList,
    SessionTracking,
    SessionStopping,
    SessionError,
    SessionStations, /* passive station observation for one AP (own firmware, feat sta_scan) */
} SessionState;

typedef enum {
    StaStartOk = 0,
    StaStartUnsupported, /* no IDENT or firmware without feat sta_scan */
    StaStartBusy, /* a LISTAP sweep is still running on the board */
    StaStartInvalid, /* bad index or wrong state */
} StaStartResult;

typedef enum {
    StaRunActive = 0, /* status lines arrive */
    StaRunWaiting, /* started, no status line yet */
    StaRunNoResponse, /* no status line for sta_timeout_ms: board gone or UART problem */
    StaRunEnded, /* firmware sent STAS:END (e.g. its own idle timeout) */
    StaRunRejected, /* firmware answered ERR:STA_START:... */
} StaRunState;

typedef enum {
    TrackModeCompat = 0, /* repeated LISTAP sweeps (original 5Ghost firmware) */
    TrackModeFast, /* RSSI_START streaming (own firmware with feat=rssi_track) */
    TrackModeRadar, /* RADAR streaming (official 5Ghost firmware with cap 'R', Signal Radar) */
} TrackMode;

typedef void (*SessionSendFn)(const char* cmd, void* ctx);
/* Called for every recorded measurement (raw may be RSSI_NONE). */
typedef void (*SessionSampleFn)(const uint8_t bssid[6], uint16_t channel, int16_t raw, uint32_t t_ms, void* ctx);

typedef struct {
    uint32_t probe_interval_ms; /* HELLO retry */
    uint32_t probe_timeout_ms; /* give up -> continue without ident */
    uint32_t sweep_timeout_ms; /* LISTAP must finish within */
    uint32_t track_interval_ms; /* pause between sweeps / expected sample period */
    uint32_t fast_watchdog_ms; /* fast mode: record a miss after this silence */
    uint32_t fast_keepalive_ms; /* fast mode: PING period */
    uint32_t sta_timeout_ms; /* station scan: no STAS: line for this long -> StaRunNoResponse */
    uint8_t max_timeouts; /* consecutive sweep timeouts -> ERROR */
    uint8_t filter_window;
    RssiMode filter_mode;
    uint8_t trend_hysteresis_db;
    bool scan_three_rounds; /* "LISTAP 3" instead of "LISTAP" (needs fw >= 2.8.0) */
    bool allow_fast_mode;
} SessionConfig;

typedef struct {
    SessionConfig cfg;
    SessionState state;
    SessionSendFn send;
    SessionSampleFn on_sample;
    void* ctx;

    WrfIdent ident;
    bool have_ident;
    uint32_t probe_started_ms;
    uint32_t probe_last_ms;

    ApTable table;
    uint16_t scan_aps; /* AP lines accepted in the running/last sweep */
    uint16_t malformed_lines;
    uint16_t unknown_lines;

    bool sweep_in_flight;
    uint32_t sweep_started_ms;
    bool scan_pending; /* GUI asked for a scan while a sweep was still running */
    uint32_t next_sweep_ms;
    uint8_t consecutive_timeouts;
    uint32_t sweeps_done;

    TrackMode mode;
    uint8_t target[6];
    uint16_t target_channel;
    bool target_set;
    bool target_is_station; /* target is a client MAC (own firmware, fast mode only) */
    RssiFilter filter;
    uint32_t fast_last_ms;
    uint32_t fast_ping_ms; /* keep-alive: own firmware ends streams after 60 s of silence */

    /* station observation */
    StaTable sta;
    uint8_t sta_bssid[6];
    bool sta_valid; /* sta_bssid/sta_channel name the last observed AP */
    uint16_t sta_channel;
    StaRunState sta_run;
    bool sta_stock; /* station overview uses the official firmware's one-shot STASCAN, not STA_START */
    WrfStaStatus sta_status; /* last STAS: line */
    bool sta_have_status;
    uint32_t sta_started_ms;
    uint32_t sta_status_ms; /* local time of the last STAS: line */
    uint32_t sta_ping_ms;
    uint16_t sta_bad_lines; /* malformed STA2:/STAS: lines during the scan */

    char error[WRF_ERR_MAX];
    char last_fw_error[WRF_ERR_MAX];
} Session;

void session_default_config(SessionConfig* cfg);
void session_init(Session* s, const SessionConfig* cfg, SessionSendFn send, SessionSampleFn on_sample, void* ctx);

/* Send HELLO and wait for IDENT (non-fatal if none arrives). */
void session_probe(Session* s, uint32_t now_ms);
/* Start a fresh AP scan (deferred if a sweep is still running). */
void session_start_scan(Session* s, uint32_t now_ms);
/* Track the AP at table index idx. Returns false if idx is invalid. */
bool session_track(Session* s, uint16_t idx, uint32_t now_ms);
/* Leave tracking/scanning. Running sweeps finish in the background. */
void session_stop(Session* s, uint32_t now_ms);
/* Final teardown before the UART is closed. */
void session_shutdown(Session* s);

void session_on_line(Session* s, const char* line, uint32_t now_ms);
void session_tick(Session* s, uint32_t now_ms);

/* Only updated config fields that are safe to change at runtime. */
void session_set_interval(Session* s, uint32_t interval_ms);
void session_set_filter(Session* s, uint8_t window, RssiMode mode);

bool session_fast_mode_available(const Session* s);
/* Short label of the active/available RSSI backend for the board-info view. */
const char* session_rssi_backend_name(const Session* s);
/* Own firmware with feat=sta_scan, or official firmware (one-shot STASCAN). */
bool session_sta_available(const Session* s);
/* Start passive station observation for the AP at table index idx. */
StaStartResult session_sta_start(Session* s, uint16_t idx, uint32_t now_ms);
/* Stop the station observation (STA_STOP) and return to AP_LIST. Keeps the table for display. */
void session_sta_stop(Session* s, uint32_t now_ms);
/* Restart the observation of the last AP without clearing the station table. */
StaStartResult session_sta_resume(Session* s, uint32_t now_ms);
/* RSSI search for one station of the observed AP, on the AP's channel. The firmware tracks frames
 * whose transmitter address is the station (RSSI_START <mac> <channel>). Needs the streaming mode
 * of the own firmware; leaves the station observation. Returns false if not possible. */
bool session_track_station(Session* s, const uint8_t mac[6], uint32_t now_ms);
const char* session_state_name(SessionState st);

#ifdef __cplusplus
}
#endif
