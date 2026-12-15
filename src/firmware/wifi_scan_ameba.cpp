/*
 * WRF firmware – radio backend for the RTL8720DN (Realtek AmebaD Arduino package 3.1.7).
 *
 * RECEIVE ONLY. Uses exactly these SDK calls (verified in the package headers, see docs/FIRMWARE.md):
 *   LwIP_Init()                       system/component/common/api/lwip_netconf.h:58
 *   wifi_on(RTW_MODE_PROMISC)         .../api/wifi/wifi_conf.h:506, mode enum wifi_constants.h:443
 *   wifi_set_promisc(level, cb, 1)    .../api/wifi/wifi_conf.h:850
 *   wifi_set_channel(ch)              .../api/wifi/wifi_conf.h:422
 *   ieee80211_frame_info_t::rssi      .../wlan/realtek/include/wifi_structures.h:211-224
 *   RTW_PROMISC_ENABLE_2              "Fetch all 802.11 packets", wifi_constants.h:553
 * Station observation reads only the 802.11 header (sta_track.c), same field offsets as Realtek's
 * promisc_callback_all() (wifi_promisc.c:388-433). Payloads are never stored or forwarded.
 * Usage pattern follows Realtek's own example promisc_test_all() in api/wifi/wifi_promisc.c:437-502;
 * switching via wifi_on(RTW_MODE_PROMISC) is what the SDK's wifi_enter_promisc_mode() does (wifi_conf.c:3203).
 * No transmit power, country/region or MAC changes are made.
 *
 * SPDX-License-Identifier: MIT
 */
/* Include order mirrors the Arduino core's own cores/ambd/wifi_drv.cpp:1-22, which pulls the
 * SDK headers in after wiring.h inside one extern "C" block (Arduino.h first clashes with lwIP). */
#include <stdint.h>
#include "wiring.h" /* millis() */

extern "C" {
#include "main.h"
#include "wifi_conf.h"
#include "wifi_constants.h"
#include "wifi_structures.h"
#include "lwip_netconf.h"
#include <osdep_service.h>

#include "beacon_parse.h"
#include "sta_track.h"
#include "config.h"
#include "wifi_scan.h"
}

#include <string.h>

/* 38 channels, same coverage as the original firmware (README 2.7.x note). 5 GHz DFS is receive only. */
static const uint8_t CHANNELS[] = {1,   2,   3,   4,   5,   6,   7,   8,   9,   10,  11,  12,  13,
                                   36,  40,  44,  48,  52,  56,  60,  64,  100, 104, 108, 112, 116,
                                   120, 124, 128, 132, 136, 140, 144, 149, 153, 157, 161, 165};
#define N_CHANNELS (sizeof(CHANNELS) / sizeof(CHANNELS[0]))
#define DWELL_MS   280u

typedef enum { RadioOff = 0, RadioIdle, RadioScanning, RadioTracking, RadioStations } RadioState;

static volatile RadioState g_state = RadioOff;
static volatile uint16_t g_cur_channel = 0;

/* scan results; written from the RTW thread, read from loop() after the sweep */
static WifiApRecord g_aps[FW_MAX_APS];
static volatile uint16_t g_ap_count = 0;
static volatile uint16_t g_ap_dropped = 0;
static uint8_t g_rounds = 1;
static uint8_t g_round = 0;
static uint8_t g_ch_idx = 0;
static uint32_t g_ch_started = 0;
static uint16_t g_ch_rejected = 0; /* channels wifi_set_channel refused in the last sweep */

/* tracking */
static uint8_t g_track[6];
static volatile int32_t g_rssi_sum = 0;
static volatile uint16_t g_rssi_n = 0;

/* station observation; written from the RTW thread, copied by loop() once per second */
static StaTrack g_sta;

static _lock g_lock;

static bool radio_on(void) {
    if(g_state != RadioOff) return true;
    LwIP_Init();
    /* wifi_on() also applies the SDK's default country code (wifi_conf.c, wifi_set_country_code);
     * this firmware never changes it. */
    if(wifi_on(RTW_MODE_PROMISC) < 0) return false;
    g_state = RadioIdle;
    return true;
}

extern "C" bool wifi_backend_init(void) {
    return radio_on();
}

extern "C" uint16_t wifi_backend_rejected_channels(void) {
    return g_ch_rejected;
}

static void promisc_cb(unsigned char* buf, unsigned int len, void* userdata) {
    /* RTW thread context: no blocking calls, short critical sections only */
    if(!buf || !userdata) return;
    const ieee80211_frame_info_t* info = (const ieee80211_frame_info_t*)userdata;
#if defined(CONFIG_UNSUPPORT_PLCPHDR_RPT) && CONFIG_UNSUPPORT_PLCPHDR_RPT
    if(info->type == RTW_RX_UNSUPPORT) return; /* buf is not an 802.11 frame then */
#endif
    _irqL irq;
    if(g_state == RadioScanning) {
        WifiApRecord rec;
        if(!wrf_parse_beacon(buf, len, g_cur_channel, info->rssi, &rec)) return;
        rtw_enter_critical(&g_lock, &irq);
        uint16_t i;
        for(i = 0; i < g_ap_count; i++) {
            if(memcmp(g_aps[i].bssid, rec.bssid, 6) == 0) break;
        }
        if(i < g_ap_count) {
            /* keep strongest RSSI of this sweep; keep a known SSID */
            if(rec.rssi > g_aps[i].rssi) g_aps[i].rssi = rec.rssi;
            if(g_aps[i].ssid_len == 0 && rec.ssid_len) {
                memcpy(g_aps[i].ssid, rec.ssid, rec.ssid_len);
                g_aps[i].ssid_len = rec.ssid_len;
            }
        } else if(g_ap_count < FW_MAX_APS) {
            g_aps[g_ap_count++] = rec;
        } else {
            g_ap_dropped++;
        }
        rtw_exit_critical(&g_lock, &irq);
    } else if(g_state == RadioStations) {
        uint32_t now = millis(); /* ISR/thread safe, wiring.c:76 */
        rtw_enter_critical(&g_lock, &irq);
        sta_track_frame(&g_sta, buf, len, info->rssi, now);
        rtw_exit_critical(&g_lock, &irq);
    } else if(g_state == RadioTracking) {
        uint8_t ta[6];
        if(!wrf_frame_ta(buf, len, ta) || memcmp(ta, g_track, 6) != 0) return;
        rtw_enter_critical(&g_lock, &irq);
        g_rssi_sum += info->rssi;
        g_rssi_n++;
        rtw_exit_critical(&g_lock, &irq);
    }
}

/* Returns false if the driver refused the channel (e.g. not allowed by the country code). */
static bool tune(uint16_t ch) {
    g_cur_channel = ch;
    return wifi_set_channel(ch) == 0;
}

/* Tune to CHANNELS[g_ch_idx] or the next channel the driver accepts.
 * Returns false when the sweep (all rounds) is complete. */
static bool tune_next_valid(void) {
    while(g_round < g_rounds) {
        if(tune(CHANNELS[g_ch_idx])) {
            g_ch_started = millis();
            return true;
        }
        if(g_round == 0) g_ch_rejected++;
        g_ch_idx++;
        if(g_ch_idx >= N_CHANNELS) {
            g_ch_idx = 0;
            g_round++;
        }
    }
    return false;
}

static void finish_scan(uint16_t* count) {
    wifi_set_promisc(RTW_PROMISC_DISABLE, NULL, 0);
    g_state = RadioIdle;
    *count = g_ap_count;
}

extern "C" bool wifi_scan_start(uint8_t rounds) {
    if(!radio_on()) return false;
    g_ap_count = 0;
    g_ap_dropped = 0;
    g_rounds = rounds ? rounds : 1;
    g_round = 0;
    g_ch_idx = 0;
    g_ch_rejected = 0;
    g_state = RadioScanning;
    if(wifi_set_promisc(RTW_PROMISC_ENABLE_2, promisc_cb, 1) < 0) {
        g_state = RadioIdle;
        return false;
    }
    if(!tune_next_valid()) { /* driver refused every channel */
        wifi_set_promisc(RTW_PROMISC_DISABLE, NULL, 0);
        g_state = RadioIdle;
        return false;
    }
    return true;
}

extern "C" WifiPollResult wifi_scan_poll(uint16_t* count) {
    if(g_state != RadioScanning) return WifiPollError;
    if(millis() - g_ch_started < DWELL_MS) return WifiPollBusy;
    g_ch_idx++;
    if(g_ch_idx >= N_CHANNELS) {
        g_ch_idx = 0;
        g_round++;
    }
    if(!tune_next_valid()) {
        finish_scan(count);
        return WifiPollDone;
    }
    return WifiPollBusy;
}

extern "C" bool wifi_scan_get(uint16_t idx, WifiApRecord* out) {
    if(idx >= g_ap_count) return false;
    *out = g_aps[idx];
    return true;
}

extern "C" void wifi_scan_abort(void) {
    wifi_set_promisc(RTW_PROMISC_DISABLE, NULL, 0);
    if(g_state != RadioOff) g_state = RadioIdle;
}

extern "C" bool wifi_rssi_start(const uint8_t bssid[6], uint16_t channel) {
    if(!radio_on()) return false;
    memcpy(g_track, bssid, 6);
    g_rssi_sum = 0;
    g_rssi_n = 0;
    g_state = RadioTracking;
    if(wifi_set_promisc(RTW_PROMISC_ENABLE_2, promisc_cb, 1) < 0) {
        g_state = RadioIdle;
        return false;
    }
    if(!tune(channel)) { /* channel not allowed: report failure, never listen elsewhere */
        wifi_set_promisc(RTW_PROMISC_DISABLE, NULL, 0);
        g_state = RadioIdle;
        return false;
    }
    return true;
}

extern "C" bool wifi_rssi_read(int16_t* rssi) {
    _irqL irq;
    rtw_enter_critical(&g_lock, &irq);
    int32_t sum = g_rssi_sum;
    uint16_t n = g_rssi_n;
    g_rssi_sum = 0;
    g_rssi_n = 0;
    rtw_exit_critical(&g_lock, &irq);
    if(n == 0) return false;
    *rssi = (int16_t)(sum / (int32_t)n);
    return true;
}

extern "C" bool wifi_sta_start(const uint8_t bssid[6], uint16_t channel) {
    if(!radio_on()) return false;
    _irqL irq;
    rtw_enter_critical(&g_lock, &irq);
    sta_track_init(&g_sta, bssid);
    rtw_exit_critical(&g_lock, &irq);
    g_state = RadioStations;
    if(wifi_set_promisc(RTW_PROMISC_ENABLE_2, promisc_cb, 1) < 0) {
        g_state = RadioIdle;
        return false;
    }
    if(!tune(channel)) { /* one fixed channel: the AP's; never listen elsewhere */
        wifi_set_promisc(RTW_PROMISC_DISABLE, NULL, 0);
        g_state = RadioIdle;
        return false;
    }
    return true;
}

extern "C" bool wifi_sta_snapshot(StaTrack* out, uint32_t now_ms) {
    if(g_state != RadioStations) return false;
    _irqL irq;
    rtw_enter_critical(&g_lock, &irq);
    sta_track_expire(&g_sta, now_ms);
    *out = g_sta;
    for(uint16_t i = 0; i < g_sta.count; i++)
        g_sta.e[i].dirty = false;
    rtw_exit_critical(&g_lock, &irq);
    return true;
}

extern "C" void wifi_sta_stop(void) {
    wifi_set_promisc(RTW_PROMISC_DISABLE, NULL, 0);
    if(g_state != RadioOff) g_state = RadioIdle;
}

extern "C" void wifi_rssi_stop(void) {
    wifi_set_promisc(RTW_PROMISC_DISABLE, NULL, 0);
    if(g_state != RadioOff) g_state = RadioIdle;
}
