/*
 * WRF firmware – passive station (client) observation for ONE selected BSSID (pure C11).
 *
 * Input: raw 802.11 frames as delivered by the AmebaD promiscuous callback with
 * RTW_PROMISC_ENABLE_2 ("Fetch all 802.11 packets", wifi_constants.h:553); frame control at
 * byte 0, addr1 at 4, addr2 at 10, addr3 at 16 (same offsets as Realtek's promisc_callback_all,
 * wifi_promisc.c:388-433). Only header fields are read, never the frame body / payload.
 *
 * A station is only recorded when the header ties it to the selected BSSID:
 *   D  data/null frame station -> AP   (ToDS=1, FromDS=0, addr1 == BSSID, addr2 = station)
 *   R  data frame AP -> station        (ToDS=0, FromDS=1, addr2 == BSSID, addr1 = unicast station)
 *   A  (re)association request/response between station and BSSID
 *   U  authentication between station and BSSID
 *   P  probe request/response between station and BSSID (only scanning, no association)
 *   L  deauthentication / disassociation between station and BSSID
 * WDS (ToDS=1, FromDS=1), ad-hoc data, control frames and group addresses are ignored.
 * RSSI is stored only from frames the station itself transmitted (addr2 == station).
 *
 * Bounded: STA_TRACK_MAX entries, entries unseen for STA_TRACK_MAX_AGE_MS are removed.
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define STA_TRACK_MAX        32u
#define STA_TRACK_MAX_AGE_MS 300000u /* 5 min unseen -> removed */
#define STA_TRACK_EVICT_MS   60000u /* table full: replace an entry unseen for at least this long */

/* evidence flags */
#define STA_EV_DATA_TX  0x01u /* 'D' */
#define STA_EV_DATA_RX  0x02u /* 'R' */
#define STA_EV_ASSOC    0x04u /* 'A' */
#define STA_EV_AUTH     0x08u /* 'U' */
#define STA_EV_PROBE    0x10u /* 'P' */
#define STA_EV_LEAVE    0x20u /* 'L' */

typedef struct {
    uint8_t mac[6];
    uint8_t flags; /* STA_EV_* seen so far */
    uint8_t last; /* STA_EV_* of the most recent frame */
    bool rssi_valid;
    int8_t rssi; /* from the last frame the station transmitted */
    uint32_t rssi_ms;
    uint32_t frames;
    uint32_t first_ms;
    uint32_t last_ms;
    bool dirty; /* changed since the last report */
} StaEntry;

typedef struct {
    uint8_t bssid[6];
    StaEntry e[STA_TRACK_MAX];
    uint16_t count;
    uint32_t frames_all; /* every frame handed in */
    uint32_t frames_bss; /* frames that referenced the BSSID */
    uint32_t frames_ignored; /* referenced the BSSID but gave no station (beacons, group traffic, WDS) */
    uint32_t full_drops; /* stations not stored because the table was full */
} StaTrack;

typedef enum {
    StaFrameIgnored = 0, /* not related to the BSSID or not usable */
    StaFrameBssOnly, /* related to the BSSID but no station (e.g. beacon) */
    StaFrameStation, /* a station entry was created/updated */
    StaFrameDropped, /* station seen but the table was full */
} StaFrameResult;

void sta_track_init(StaTrack* t, const uint8_t bssid[6]);
StaFrameResult sta_track_frame(StaTrack* t, const uint8_t* f, size_t len, int8_t rssi, uint32_t now_ms);
/* Remove entries unseen for STA_TRACK_MAX_AGE_MS. Returns number removed. */
uint16_t sta_track_expire(StaTrack* t, uint32_t now_ms);
/* Letter for one STA_EV_* bit ('D','R','A','U','P','L'), '-' for none. */
char sta_ev_letter(uint8_t ev);
/* Flags as letters in fixed order "DRAUPL" (only set ones), at least "-". out >= 7 bytes. */
void sta_ev_string(uint8_t flags, char out[7]);

#ifdef __cplusplus
}
#endif
