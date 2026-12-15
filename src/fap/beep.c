/*
 * WiFi RSSI Finder – audio cue for the RSSI search. See beep.h.
 * SPDX-License-Identifier: MIT
 */
#include "beep.h"

/* One entry per 5 dB from BEEP_RSSI_MIN to BEEP_RSSI_MAX (13 entries). Pitch rises by ~13 % per
 * step (about two semitones), the period shrinks by ~19 % per step. */
static const uint16_t FREQ[13] = {440, 500, 565, 640, 725, 820, 930, 1050, 1190, 1350, 1530, 1730, 1960};
static const uint16_t PERIOD[13] = {1200, 970, 790, 640, 520, 420, 340, 280, 225, 180, 145, 115, 90};

static uint16_t lerp(const uint16_t* t, int step, int frac5) {
    if(step >= 12) return t[12];
    return (uint16_t)(t[step] + ((int)t[step + 1] - (int)t[step]) * frac5 / 5);
}

bool beep_tone_for_rssi(int16_t rssi, BeepTone* out) {
    if(rssi < -120 || rssi > -1) return false;
    int v = rssi < BEEP_RSSI_MIN ? BEEP_RSSI_MIN : (rssi > BEEP_RSSI_MAX ? BEEP_RSSI_MAX : rssi);
    int d = v - BEEP_RSSI_MIN; /* 0 .. 60 */
    int step = d / 5, frac = d % 5;
    out->freq_hz = lerp(FREQ, step, frac);
    out->period_ms = lerp(PERIOD, step, frac);
    uint16_t on = (uint16_t)(out->period_ms / 2);
    out->on_ms = on > 60 ? 60 : (on < 30 ? 30 : on);
    return true;
}

bool beep_value_usable(uint32_t age_ms, bool station) {
    return age_ms <= (station ? BEEP_MAX_AGE_STATION_MS : BEEP_MAX_AGE_AP_MS);
}
