/*
 * WRF firmware – passive parsing of received 802.11 beacon / probe response frames (pure C11).
 * Input is the raw 802.11 frame as delivered by the AmebaD promiscuous callback with
 * RTW_PROMISC_ENABLE_2 (frame control at byte 0; see Realtek wifi_promisc.c,
 * promisc_callback_all). All IE accesses are bounds checked.
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wifi_scan.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Realtek security bitmask values (same as the original firmware reports, audit §5). */
#define WRF_SEC_WEP  0x00000001u
#define WRF_SEC_TKIP 0x00000002u
#define WRF_SEC_AES  0x00000004u
#define WRF_SEC_WPA  0x00200000u
#define WRF_SEC_WPA2 0x00400000u
#define WRF_SEC_WPA3 0x00800000u

/* Transmitter address (addr2) of any 802.11 frame with at least a 16 byte header. */
bool wrf_frame_ta(const uint8_t* f, size_t len, uint8_t ta[6]);

/* Parse a beacon (subtype 8) or probe response (subtype 5).
 * channel_hint is the channel the radio was tuned to; the DS Parameter Set / HT Operation
 * IE overrides it when present (adjacent channel reception on 2.4 GHz).
 * Returns false for any other frame or a malformed one. rssi is copied as given. */
bool wrf_parse_beacon(const uint8_t* f, size_t len, uint16_t channel_hint, int16_t rssi, WifiApRecord* out);

#ifdef __cplusplus
}
#endif
