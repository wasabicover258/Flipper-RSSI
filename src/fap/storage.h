/*
 * WiFi RSSI Finder – settings and CSV logs in the app's own data directory
 * (/ext/apps_data/wifi_rssi_finder/). Never touches the original app's files.
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t filter_window; /* 1..15 */
    uint8_t filter_mode; /* RssiMode */
    uint16_t interval_s; /* pause between sweeps */
    bool scan_three_rounds;
    bool csv_log;
    bool debug;
    bool allow_fast;
    bool sound; /* beep during the RSSI search */
} WrfSettings;

void wrf_settings_defaults(WrfSettings* s);
bool wrf_settings_load(WrfSettings* s);
bool wrf_settings_save(const WrfSettings* s);

typedef struct WrfCsv WrfCsv;
/* Opens a new track_<date>_<time>.csv for a target (AP BSSID or station MAC). NULL on SD errors. */
WrfCsv* wrf_csv_open(const char* ssid, const uint8_t bssid[6]);
void wrf_csv_write(WrfCsv* csv, uint32_t t_ms, const uint8_t bssid[6], uint16_t channel, int16_t raw, int16_t smoothed);
void wrf_csv_close(WrfCsv* csv);
const char* wrf_csv_name(const WrfCsv* csv);
