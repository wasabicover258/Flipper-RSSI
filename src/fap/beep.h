/*
 * WiFi RSSI Finder – audio cue for the RSSI search (pure C11, no Flipper API).
 *
 * Maps a smoothed RSSI value to a beep: the stronger the signal, the higher the pitch and the
 * shorter the pause, like a Geiger counter. Both scales are exponential in 5 dB steps and
 * interpolated per dB, so a change of 2-3 dB is already audible. The tone says nothing about
 * distance, only whether the received level goes up or down.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BEEP_RSSI_MIN (-95) /* at or below: lowest, slowest beep */
#define BEEP_RSSI_MAX (-35) /* at or above: highest, fastest beep */

typedef struct {
    uint16_t freq_hz; /* 440 .. 1960 */
    uint16_t on_ms; /* tone length */
    uint16_t period_ms; /* start-to-start time, 1200 .. 90 */
} BeepTone;

/* Tone for an RSSI value in dBm. Returns false (silence) for values outside -120..-1. */
bool beep_tone_for_rssi(int16_t rssi, BeepTone* out);

/* Whether a value of this age may still drive the beep. Stations send irregularly, so their
 * values are allowed to be older than those of an AP (which beacons every ~100 ms). */
#define BEEP_MAX_AGE_AP_MS      3000u
#define BEEP_MAX_AGE_STATION_MS 8000u
bool beep_value_usable(uint32_t age_ms, bool station);

#ifdef __cplusplus
}
#endif
