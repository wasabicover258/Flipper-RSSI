/*
 * WiFi RSSI Finder – RSSI smoothing, trend and peak hold. See rssi_filter.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "rssi_filter.h"

#include <string.h>

void rssi_filter_init(RssiFilter* f, uint8_t window, RssiMode mode, uint8_t hysteresis_db) {
    memset(f, 0, sizeof(*f));
    if(window < 1) window = 1;
    if(window > RSSI_FILTER_WINDOW_MAX) window = RSSI_FILTER_WINDOW_MAX;
    f->window = window;
    f->mode = mode;
    f->trend_hysteresis_db = hysteresis_db;
    rssi_filter_reset(f);
}

void rssi_filter_reset(RssiFilter* f) {
    uint8_t w = f->window;
    RssiMode m = f->mode;
    uint8_t h = f->trend_hysteresis_db;
    memset(f, 0, sizeof(*f));
    f->window = w;
    f->mode = m;
    f->trend_hysteresis_db = h;
    f->last_raw = RSSI_NONE;
    f->smoothed = RSSI_NONE;
    f->peak = RSSI_NONE;
    f->trend = RssiTrendUnknown;
}

void rssi_filter_reset_peak(RssiFilter* f) {
    f->peak = f->smoothed;
    f->peak_ms = f->last_valid_ms;
}

/* Collect up to `window` most recent VALID raw samples (newest first). */
static uint8_t recent_valid(const RssiFilter* f, int16_t* out, uint8_t window) {
    uint8_t n = 0;
    for(uint16_t k = 0; k < f->hist_count && n < window; k++) {
        uint16_t idx = (uint16_t)((f->hist_head + RSSI_FILTER_HISTORY_LEN - 1 - k) % RSSI_FILTER_HISTORY_LEN);
        if(f->history[idx].raw != RSSI_NONE) out[n++] = f->history[idx].raw;
    }
    return n;
}

static int16_t median(int16_t* v, uint8_t n) {
    /* insertion sort, n <= 15 */
    for(uint8_t i = 1; i < n; i++) {
        int16_t x = v[i];
        int j = i - 1;
        while(j >= 0 && v[j] > x) {
            v[j + 1] = v[j];
            j--;
        }
        v[j + 1] = x;
    }
    if(n % 2) return v[n / 2];
    /* even: average of middle values, rounded toward the stronger signal */
    int s = v[n / 2 - 1] + v[n / 2];
    return (int16_t)(s >= 0 ? (s + 1) / 2 : -((-s) / 2));
}

static int16_t mean(const int16_t* v, uint8_t n) {
    int32_t s = 0;
    for(uint8_t i = 0; i < n; i++) s += v[i];
    /* round half away from zero */
    int32_t q = (s >= 0) ? (s + n / 2) / n : -((-s + n / 2) / n);
    return (int16_t)q;
}

/* Trend: compare the current smoothed value with the smoothed value `window`
 * valid samples ago (or the oldest available). */
static RssiTrend compute_trend(const RssiFilter* f) {
    int16_t ref = RSSI_NONE;
    uint8_t seen = 0;
    for(uint16_t k = 1; k < f->hist_count; k++) {
        uint16_t idx = (uint16_t)((f->hist_head + RSSI_FILTER_HISTORY_LEN - 1 - k) % RSSI_FILTER_HISTORY_LEN);
        if(f->smoothed_hist[idx] == RSSI_NONE) continue;
        ref = f->smoothed_hist[idx];
        if(++seen >= f->window) break;
    }
    if(ref == RSSI_NONE || f->smoothed == RSSI_NONE) return RssiTrendUnknown;
    int d = f->smoothed - ref;
    if(d >= (int)f->trend_hysteresis_db && d > 0) return RssiTrendUp;
    if(-d >= (int)f->trend_hysteresis_db && d < 0) return RssiTrendDown;
    return RssiTrendFlat;
}

void rssi_filter_add(RssiFilter* f, int16_t raw, uint32_t t_ms) {
    uint16_t idx = f->hist_head;
    f->history[idx].raw = raw;
    f->history[idx].t_ms = t_ms;
    f->hist_head = (uint16_t)((f->hist_head + 1) % RSSI_FILTER_HISTORY_LEN);
    if(f->hist_count < RSSI_FILTER_HISTORY_LEN) f->hist_count++;
    f->total_samples++;

    if(raw == RSSI_NONE) {
        f->missed_samples++;
        /* keep the last smoothed value; the UI shows its age instead of a fake reading */
        f->smoothed_hist[idx] = RSSI_NONE;
        return;
    }

    f->last_raw = raw;
    f->last_valid_ms = t_ms;
    f->have_valid = true;

    int16_t buf[RSSI_FILTER_WINDOW_MAX];
    uint8_t n = recent_valid(f, buf, f->window);
    f->smoothed = (f->mode == RssiModeMean) ? mean(buf, n) : median(buf, n);
    f->smoothed_hist[idx] = f->smoothed;

    if(f->peak == RSSI_NONE || f->smoothed > f->peak) {
        f->peak = f->smoothed;
        f->peak_ms = t_ms;
    }
    f->trend = compute_trend(f);
}

uint32_t rssi_filter_age_ms(const RssiFilter* f, uint32_t now_ms) {
    if(!f->have_valid) return UINT32_MAX;
    return now_ms - f->last_valid_ms;
}

bool rssi_filter_history_at(const RssiFilter* f, uint16_t i, RssiSample* out, int16_t* smoothed) {
    if(i >= f->hist_count) return false;
    uint16_t oldest = (uint16_t)((f->hist_head + RSSI_FILTER_HISTORY_LEN - f->hist_count) % RSSI_FILTER_HISTORY_LEN);
    uint16_t idx = (uint16_t)((oldest + i) % RSSI_FILTER_HISTORY_LEN);
    if(out) *out = f->history[idx];
    if(smoothed) *smoothed = f->smoothed_hist[idx];
    return true;
}

uint8_t rssi_bars(int16_t dbm, uint8_t max_bars) {
    if(dbm == RSSI_NONE) return 0;
    const int lo = -95, hi = -35;
    if(dbm <= lo) return 0;
    if(dbm >= hi) return max_bars;
    return (uint8_t)(((dbm - lo) * max_bars + (hi - lo) / 2) / (hi - lo));
}
