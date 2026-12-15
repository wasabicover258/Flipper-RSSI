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
} MockRadio;

extern MockRadio g_mock;

void mock_radio_reset(void);
void mock_radio_add(const char* ssid, uint8_t last, uint16_t ch, int16_t rssi, uint32_t sec, int8_t pmf);
