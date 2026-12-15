/*
 * Host mock of the radio backend (wifi_scan.h). Synthetic data only; it does not
 * describe the behaviour of real hardware.
 * SPDX-License-Identifier: MIT
 */
#include "wifi_scan_mock.h"

#include "../beacon_parse.h"

#include <string.h>

MockRadio g_mock;

void mock_radio_reset(void) {
    memset(&g_mock, 0, sizeof(g_mock));
}

void mock_radio_add(const char* ssid, uint8_t last, uint16_t ch, int16_t rssi, uint32_t sec, int8_t pmf) {
    if(g_mock.n >= MOCK_MAX) return;
    WifiApRecord* r = &g_mock.aps[g_mock.n++];
    memset(r, 0, sizeof(*r));
    uint8_t m[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, last};
    memcpy(r->bssid, m, 6);
    size_t l = strlen(ssid);
    if(l > 32) l = 32;
    memcpy(r->ssid, ssid, l);
    r->ssid_len = (uint8_t)l;
    r->channel = ch;
    r->rssi = rssi;
    r->security = sec;
    r->pmf = pmf;
}

bool wifi_scan_start(uint8_t rounds) {
    (void)rounds;
    if(g_mock.fail_start) return false;
    g_mock.scanning = true;
    g_mock.polls = 0;
    g_mock.scan_starts++;
    return true;
}

WifiPollResult wifi_scan_poll(uint16_t* count) {
    if(!g_mock.scanning) return WifiPollError;
    if(g_mock.hang) return WifiPollBusy;
    if(++g_mock.polls < g_mock.polls_until_done) return WifiPollBusy;
    g_mock.scanning = false;
    if(g_mock.fail_scan) return WifiPollError;
    *count = g_mock.n;
    return WifiPollDone;
}

bool wifi_scan_get(uint16_t idx, WifiApRecord* out) {
    if(idx >= g_mock.n) return false;
    *out = g_mock.aps[idx];
    return true;
}

bool wifi_sta_start(const uint8_t bssid[6], uint16_t channel) {
    if(g_mock.fail_sta) return false;
    sta_track_init(&g_mock.sta, bssid);
    g_mock.sta_on = true;
    g_mock.sta_channel = channel;
    return true;
}

bool wifi_sta_snapshot(StaTrack* out, uint32_t now_ms) {
    if(!g_mock.sta_on) return false;
    sta_track_expire(&g_mock.sta, now_ms);
    *out = g_mock.sta;
    for(uint16_t i = 0; i < g_mock.sta.count; i++)
        g_mock.sta.e[i].dirty = false;
    return true;
}

void wifi_sta_stop(void) {
    g_mock.sta_on = false;
}

void mock_radio_frame(const uint8_t* frame, size_t len, int8_t rssi, uint32_t now_ms) {
    if(g_mock.sta_on) sta_track_frame(&g_mock.sta, frame, len, rssi, now_ms);
    uint8_t ta[6];
    if(g_mock.tracking && wrf_frame_ta(frame, len, ta) && memcmp(ta, g_mock.track, 6) == 0) {
        g_mock.frame_sum += rssi;
        g_mock.frame_n++;
    }
}

void mock_build_hdr(uint8_t out[24], uint8_t fc0, uint8_t fc1, const uint8_t a1[6], const uint8_t a2[6], const uint8_t a3[6]) {
    memset(out, 0, 24);
    out[0] = fc0;
    out[1] = fc1;
    memcpy(out + 4, a1, 6);
    memcpy(out + 10, a2, 6);
    memcpy(out + 16, a3, 6);
}

void wifi_scan_abort(void) {
    g_mock.scanning = false;
    g_mock.aborts++;
}

bool wifi_rssi_start(const uint8_t bssid[6], uint16_t channel) {
    (void)channel;
    memcpy(g_mock.track, bssid, 6);
    g_mock.tracking = true;
    g_mock.frame_sum = 0;
    g_mock.frame_n = 0;
    return true;
}

bool wifi_rssi_read(int16_t* rssi) {
    if(g_mock.tracking && g_mock.frame_n) { /* injected frames take precedence over next_rssi */
        *rssi = (int16_t)(g_mock.frame_sum / (int32_t)g_mock.frame_n);
        g_mock.frame_sum = 0;
        g_mock.frame_n = 0;
        return true;
    }
    if(!g_mock.tracking || g_mock.next_rssi_missing) return false;
    *rssi = g_mock.next_rssi;
    return true;
}

void wifi_rssi_stop(void) {
    g_mock.tracking = false;
}

bool wifi_backend_init(void) {
    return true;
}

uint16_t wifi_backend_rejected_channels(void) {
    return 0;
}
