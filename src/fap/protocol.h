/*
 * WiFi RSSI Finder – UART line protocol (pure C11, no Flipper SDK dependency).
 *
 * Understands two dialects:
 *  - "compat": the documented responses of the original 5Ghost board firmware
 *    (IDENT:, AP:, APX:, SCAN:OK, ERR:), see docs/PHASE0_AUDIT.md section 5.
 *  - "wrf/2": the protocol of our own firmware, see docs/PROTOCOL.md.
 *
 * All parsers are bounded, never trust lengths from the wire and reject
 * malformed lines instead of guessing.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WRF_LINE_MAX     256u /* longer lines are dropped by the UART client */
#define WRF_SSID_MAX     32u /* 802.11 limit, bytes */
#define WRF_SSID_BUF     (WRF_SSID_MAX + 1u)
#define WRF_FW_VER_MAX   16u
#define WRF_BRAND_MAX    16u
#define WRF_FEAT_MAX     64u
#define WRF_ERR_MAX      48u
#define WRF_RSSI_INVALID INT16_MIN /* never confuse "no value" with 0 dBm */

typedef enum {
    WrfLineUnknown = 0, /* well-formed but not ours: ignore */
    WrfLineMalformed, /* recognised prefix but invalid content */
    WrfLineIdent,
    WrfLineAp,
    WrfLineApExt, /* APX: – parsed but currently only informational */
    WrfLineScanOk,
    WrfLineScanErr,
    WrfLineRssi, /* wrf/2 only */
    WrfLineRssiEnd, /* wrf/2 only */
    WrfLinePong, /* wrf/2 only */
    WrfLineError,
    WrfLineSta, /* wrf/2 feat sta_scan: STA2: */
    WrfLineStaStatus, /* STAS:<bssid>|... */
    WrfLineStaEnd, /* STAS:END */
    WrfLineRadar, /* official 5Ghost firmware (cap 'R'): RADAR:<rssi>|<pkts>|<age_ms> */
    WrfLineStaScan, /* official 5Ghost firmware: STA:<idx>|<mac>|<rssi>|<frames> (STASCAN row) */
    WrfLineStaScanOk, /* official 5Ghost firmware: STA:OK (STASCAN finished) */
} WrfLineType;

/* Station evidence flags (letters on the wire: D R A U P L), see docs/PROTOCOL.md. */
#define WRF_STA_DATA_TX 0x01u /* D: station sent data/null frames to the AP */
#define WRF_STA_DATA_RX 0x02u /* R: AP sent unicast data to the station */
#define WRF_STA_ASSOC   0x04u /* A: (re)association request/response */
#define WRF_STA_AUTH    0x08u /* U: authentication */
#define WRF_STA_PROBE   0x10u /* P: probe request/response only */
#define WRF_STA_LEAVE   0x20u /* L: deauthentication/disassociation */

typedef struct {
    char brand[WRF_BRAND_MAX];
    char fw[WRF_FW_VER_MAX];
    int proto; /* -1 if absent */
    char caps[WRF_FEAT_MAX]; /* original single-letter caps, informational */
    char feat[WRF_FEAT_MAX]; /* wrf/2 comma separated feature words */
} WrfIdent;

typedef struct {
    uint8_t bssid[6];
    char ssid[WRF_SSID_BUF]; /* printable ASCII only, '?' substitutes others */
    bool hidden; /* SSID empty on the wire */
    uint16_t channel; /* 1..196 */
    uint32_t security; /* Realtek bitmask as reported */
    int16_t rssi; /* dBm, WRF_RSSI_INVALID if not plausible */
    int8_t pmf; /* -1 unknown, 0 off, 1 capable, 2 required */
} WrfAp;

typedef struct {
    uint8_t bssid[6];
    uint16_t channel;
    int16_t rssi; /* WRF_RSSI_INVALID if the firmware reported "no frame" */
    uint32_t fw_ms; /* firmware timestamp, 0 if absent */
} WrfRssi;

typedef struct {
    uint8_t mac[6];
    uint8_t flags; /* WRF_STA_* */
    uint8_t last; /* single WRF_STA_* bit of the most recent frame, 0 if unknown */
    int16_t rssi; /* WRF_RSSI_INVALID if the station was never heard transmitting */
    uint32_t rssi_age_ms; /* age of rssi at the time of the line */
    uint32_t frames;
    uint32_t first_ago_ms;
    uint32_t last_ago_ms;
} WrfSta;

typedef struct {
    uint8_t bssid[6];
    uint16_t channel;
    uint16_t stations;
    uint32_t frames_all;
    uint32_t frames_bss;
    uint32_t full_drops;
    uint32_t elapsed_ms;
} WrfStaStatus;

/* official 5Ghost firmware RADAR stream line: RADAR:<rssi>|<pkts>|<age_ms> */
typedef struct {
    int16_t rssi; /* dBm, WRF_RSSI_INVALID if no plausible value / no frame in the period */
    uint16_t pkts; /* frames counted by the firmware in this period (0 = silence) */
    uint32_t age_ms; /* age of the reported measurement on the board */
} WrfRadar;

/* official 5Ghost firmware STASCAN row: STA:<idx>|<mac>|<rssi>|<frames> */
typedef struct {
    uint16_t idx;
    uint8_t mac[6];
    int16_t rssi; /* dBm, WRF_RSSI_INVALID if not plausible */
    uint32_t frames;
} WrfStaScan;

typedef struct {
    WrfLineType type;
    union {
        WrfIdent ident;
        WrfAp ap;
        WrfRssi rssi;
        WrfSta sta;
        WrfStaStatus sta_status;
        WrfRadar radar;
        WrfStaScan sta_scan;
        char error[WRF_ERR_MAX]; /* text after "ERR:" / "SCAN:ERR" */
    } u;
} WrfLine;

/* Classify and parse one line (without trailing '\n'; a trailing '\r' is tolerated). */
WrfLineType wrf_parse_line(const char* line, WrfLine* out);

/* "AA:BB:CC:DD:EE:FF" or "AABBCCDDEEFF" (either case) -> 6 bytes. */
bool wrf_parse_mac(const char* s, size_t len, uint8_t mac[6]);
/* Writes "AA:BB:CC:DD:EE:FF" (18 bytes incl. NUL). */
void wrf_format_mac(const uint8_t mac[6], char out[18]);
/* Writes "AABBCCDDEEFF" (13 bytes incl. NUL) – colon-less, as RADAR/STASCAN expect. */
void wrf_format_mac12(const uint8_t mac[6], char out[13]);

/* True if the ident advertises a wrf/2 feature word (e.g. "rssi_track"). */
bool wrf_ident_has_feat(const WrfIdent* id, const char* word);
/* True if the official single-letter caps string contains this capability letter
 * (e.g. 'R' = Signal Radar / per-target RSSI on the 5Ghost firmware). */
bool wrf_ident_has_cap(const WrfIdent* id, char letter);

/* Band helper: channel > 14 is 5 GHz on this hardware (see audit). */
static inline bool wrf_channel_is_5ghz(uint16_t ch) {
    return ch > 14;
}

/* Short security label for a Realtek security bitmask ("OPEN", "WPA2", "WPA3", ...). */
const char* wrf_security_label(uint32_t security);

/* Build "RSSI_START <bssid> <ch>\n" into buf. Returns length or 0 on overflow. */
size_t wrf_cmd_rssi_start(char* buf, size_t size, const uint8_t bssid[6], uint16_t channel);
/* Build "STA_START <bssid> <ch>\n" into buf. Returns length or 0 on overflow. */
size_t wrf_cmd_sta_start(char* buf, size_t size, const uint8_t bssid[6], uint16_t channel);
/* official 5Ghost firmware: "RADAR <kind> <mac12> <ch>\n", kind 'W' (AP) or 'S' (station).
 * Returns length or 0 on overflow / invalid kind. */
size_t wrf_cmd_radar(char* buf, size_t size, char kind, const uint8_t mac[6], uint16_t channel);
/* official 5Ghost firmware: "STASCAN <bssid12> <ch> 8\n". Returns length or 0 on overflow. */
size_t wrf_cmd_stascan(char* buf, size_t size, const uint8_t bssid[6], uint16_t channel);
/* One evidence letter -> WRF_STA_* bit, 0 if not a valid letter. */
uint8_t wrf_sta_flag(char c);

#ifdef __cplusplus
}
#endif
