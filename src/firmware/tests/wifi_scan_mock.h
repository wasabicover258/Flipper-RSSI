/* Host mock of the radio backend. SPDX-License-Identifier: MIT */
#pragma once

#include "../wifi_scan.h"

#define MOCK_MAX 80

typedef struct {
    WifiApRecord aps[MOCK_MAX];
    uint16_t n;
    bool scanning;
    bool tracking;
    bool fail_start;
    bool fail_scan;
    bool hang;
    int polls;
    int polls_until_done;
    int scan_starts;
    int aborts;
    uint8_t track[6];
    int16_t next_rssi;
    bool next_rssi_missing;
    /* tracking by injected frames, same rule as the Ameba backend: transmitter address == target */
    int32_t frame_sum;
    uint16_t frame_n;
    /* station observation: frames injected by the tests / simulator script */
    bool sta_on;
    bool fail_sta;
    uint16_t sta_channel;
    StaTrack sta;
} MockRadio;

extern MockRadio g_mock;

void mock_radio_reset(void);
void mock_radio_add(const char* ssid, uint8_t last, uint16_t ch, int16_t rssi, uint32_t sec, int8_t pmf);
/* Feed one synthetic 802.11 header into the running station observation or RSSI search
 * (no-op if neither runs). In the search a frame counts when its transmitter is the target. */
void mock_radio_frame(const uint8_t* frame, size_t len, int8_t rssi, uint32_t now_ms);
/* Build a 24 byte header: fc0/fc1, addr1..3. */
void mock_build_hdr(uint8_t out[24], uint8_t fc0, uint8_t fc1, const uint8_t a1[6], const uint8_t a2[6], const uint8_t a3[6]);
