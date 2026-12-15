/*
 * WiFi RSSI Finder – RSSI smoothing, trend and peak hold (pure C11).
 *
 * Raw samples and their timestamps are kept separately from the smoothed value.
 * A missing measurement is recorded as "invalid" and never treated as 0 dBm.
 * RSSI is NOT a distance: the values only show a relative trend.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RSSI_FILTER_WINDOW_MAX  15u
#define RSSI_FILTER_HISTORY_LEN 100u
#define RSSI_NONE               INT16_MIN

typedef enum {
    RssiModeMedian = 0,
    RssiModeMean = 1,
} RssiMode;

typedef enum {
    RssiTrendUnknown = 0,
    RssiTrendDown,
    RssiTrendFlat,
    RssiTrendUp,
} RssiTrend;

typedef struct {
    int16_t raw; /* RSSI_NONE if the target was not seen */
    uint32_t t_ms; /* host time of the sample */
} RssiSample;

typedef struct {
    /* configuration */
    uint8_t window; /* 1..RSSI_FILTER_WINDOW_MAX */
    RssiMode mode;
    uint8_t trend_hysteresis_db; /* minimum change for Up/Down */

    /* state */
    RssiSample history[RSSI_FILTER_HISTORY_LEN]; /* ring of raw samples incl. invalid */
    uint16_t hist_head; /* next write position */
    uint16_t hist_count;
    int16_t smoothed_hist[RSSI_FILTER_HISTORY_LEN]; /* smoothed value after each sample */

    int16_t last_raw; /* RSSI_NONE until the first valid sample */
    uint32_t last_valid_ms;
    bool have_valid;
    int16_t smoothed; /* RSSI_NONE until the first valid sample */
    int16_t peak; /* highest smoothed value since reset */
    uint32_t peak_ms;
    RssiTrend trend;
    uint32_t total_samples;
    uint32_t missed_samples;
} RssiFilter;

void rssi_filter_init(RssiFilter* f, uint8_t window, RssiMode mode, uint8_t hysteresis_db);
void rssi_filter_reset(RssiFilter* f); /* keeps configuration */
void rssi_filter_reset_peak(RssiFilter* f);

/* Add one measurement. raw == RSSI_NONE records a miss. */
void rssi_filter_add(RssiFilter* f, int16_t raw, uint32_t t_ms);

/* Milliseconds since the last valid sample, or UINT32_MAX if none. */
uint32_t rssi_filter_age_ms(const RssiFilter* f, uint32_t now_ms);

/* i = 0 is the oldest kept sample. Returns false if out of range. */
bool rssi_filter_history_at(const RssiFilter* f, uint16_t i, RssiSample* out, int16_t* smoothed);

/* Map dBm to 0..max_bars (-95 dBm -> 0, -35 dBm -> max). Pure display scale, not distance. */
uint8_t rssi_bars(int16_t dbm, uint8_t max_bars);

#ifdef __cplusplus
}
#endif
