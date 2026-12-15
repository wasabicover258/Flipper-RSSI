/*
 * WRF firmware – radio backend interface.
 *
 * Only RECEIVE operations: passive scan, RSSI of a known BSSID, passive station observation.
 * Implementations:
 *   tests/wifi_scan_mock.c   host mock (synthetic data, used by the unit tests and the simulator)
 *   wifi_scan_ameba.cpp      RTL8720DN / AmebaD Arduino package 3.1.7
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sta_track.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t bssid[6];
    uint8_t ssid[32]; /* raw bytes, may contain anything */
    uint8_t ssid_len;
    uint16_t channel;
    uint32_t security; /* Realtek style bitmask */
    int16_t rssi;
    int8_t pmf; /* -1 unknown, 0 off, 1 capable, 2 required */
} WifiApRecord;

typedef enum {
    WifiPollBusy = 0,
    WifiPollDone,
    WifiPollError,
} WifiPollResult;

/* Start a passive sweep over all supported channels. Must not block. */
bool wifi_scan_start(uint8_t rounds);
/* Poll the sweep. On Done, *count records are available via wifi_scan_get. */
WifiPollResult wifi_scan_poll(uint16_t* count);
bool wifi_scan_get(uint16_t idx, WifiApRecord* out);
void wifi_scan_abort(void);

/* Begin listening for beacons of one BSSID on one channel (receive only). */
bool wifi_rssi_start(const uint8_t bssid[6], uint16_t channel);
/* Latest RSSI since the previous call. Returns false if no frame was received. */
bool wifi_rssi_read(int16_t* rssi);
void wifi_rssi_stop(void);

/* Passive station observation for one BSSID on one channel (receive only, headers only). */
bool wifi_sta_start(const uint8_t bssid[6], uint16_t channel);
/* Copy the live table into *out (expires old entries, clears the dirty flags in the live table). */
bool wifi_sta_snapshot(StaTrack* out, uint32_t now_ms);
void wifi_sta_stop(void);

/* Switch the radio on (receive only). Optional: start/rssi_start do it lazily otherwise. */
bool wifi_backend_init(void);
/* Number of channels the driver refused during the last sweep (diagnostics). */
uint16_t wifi_backend_rejected_channels(void);

#ifdef __cplusplus
}
#endif
