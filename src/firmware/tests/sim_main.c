/*
 * Firmware simulator for exercising tools/wrf_serial_test.py without hardware:
 * the real firmware core (app_main, uart_protocol) with the mock radio, speaking over
 * stdin/stdout instead of a UART. Synthetic data only; says nothing about real radio behaviour.
 * Windows only (uses PeekNamedPipe for non-blocking stdin).
 * SPDX-License-Identifier: MIT
 */
#include "../app_main.h"
#include "../config.h"
#include "wifi_scan_mock.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

/* SYNTHETIC stations for the station scan (locally administered MACs 02:53:49:4D:xx:xx, "SIM"). */
static void sim_station_frames(uint32_t now) {
    static uint32_t next = 0;
    if((!g_mock.sta_on && !g_mock.tracking) || now < next) return;
    next = now + 250;
    const uint8_t* B = g_mock.sta.bssid;
    if(!g_mock.sta_on) { /* RSSI search: only s1 transmits, so an AP search is not affected */
        uint8_t s1t[6] = {0x02, 0x53, 0x49, 0x4D, 0x00, 0x01}, h1[24];
        mock_build_hdr(h1, 0x08, 0x01, B, s1t, B);
        mock_radio_frame(h1, sizeof(h1), (int8_t)(-52 - (int)((now / 1000) % 9)), now);
        return;
    }
    uint8_t s1[6] = {0x02, 0x53, 0x49, 0x4D, 0x00, 0x01}; /* sends data to the AP: D, with RSSI */
    uint8_t s2[6] = {0x02, 0x53, 0x49, 0x4D, 0x00, 0x02}; /* only receives data from the AP: R, no RSSI */
    uint8_t s3[6] = {0x02, 0x53, 0x49, 0x4D, 0x00, 0x03}; /* probes only: P */
    uint8_t s4[6] = {0x02, 0x53, 0x49, 0x4D, 0x00, 0x04}; /* associates, later deauth: A then L */
    uint8_t h[24];
    uint32_t phase = (now / 250) % 40;
    mock_build_hdr(h, 0x08, 0x01, B, s1, B); /* data, ToDS */
    mock_radio_frame(h, sizeof(h), (int8_t)(-58 - (int)(phase % 5)), now);
    if(phase % 2 == 0) {
        mock_build_hdr(h, 0x88, 0x02, s2, B, B); /* QoS data, FromDS */
        mock_radio_frame(h, sizeof(h), -49, now);
    }
    if(phase == 5 || phase == 25) {
        mock_build_hdr(h, 0x50, 0x00, s3, B, B); /* probe response AP -> station */
        mock_radio_frame(h, sizeof(h), -49, now);
    }
    if(phase == 3) {
        mock_build_hdr(h, 0x00, 0x00, B, s4, B); /* assoc request station -> AP */
        mock_radio_frame(h, sizeof(h), -71, now);
    }
    if(phase == 30) {
        mock_build_hdr(h, 0xC0, 0x00, s4, B, B); /* deauth AP -> station */
        mock_radio_frame(h, sizeof(h), -49, now);
    }
}

static void emit(const char* line, void* ctx) {
    (void)ctx;
    fputs(line, stdout);
    fflush(stdout);
}

int main(void) {
    mock_radio_reset();
    mock_radio_add("HomeNet", 0x01, 6, -48, 0x00400004u, 1);
    mock_radio_add("HomeNet-5G", 0x02, 44, -61, 0x00C00004u, 2);
    mock_radio_add("Pipe|Name", 0x03, 11, -77, 0x00400004u, 0);
    mock_radio_add("Caf\xC3\xA9", 0x04, 149, -83, 0x00800004u, 2);
    mock_radio_add("", 0x05, 1, -90, 0x00000000u, 0);
    g_mock.polls_until_done = 1500;
    g_mock.next_rssi = -55;

    FwApp app;
    fw_app_init(&app, emit, NULL);
    printf("\n# WRF firmware " WRF_FW_VERSION " ready, radio=ok (SIMULATOR)\n");
    fflush(stdout);

    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    for(;;) {
        DWORD avail = 0;
        if(!PeekNamedPipe(in, NULL, 0, NULL, &avail, NULL)) break; /* pipe closed */
        while(avail > 0) {
            char buf[64];
            DWORD n = 0;
            DWORD want = avail < sizeof(buf) ? avail : (DWORD)sizeof(buf);
            if(!ReadFile(in, buf, want, &n, NULL) || n == 0) return 0;
            for(DWORD i = 0; i < n; i++) fw_app_rx_byte(&app, (uint8_t)buf[i], GetTickCount());
            avail -= n;
        }
        uint32_t now = GetTickCount();
        /* slow synthetic drift, every 7th period missing */
        g_mock.next_rssi = (int16_t)(-55 - (int)((now / 1000) % 8));
        g_mock.next_rssi_missing = ((now / 500) % 7) == 0;
        sim_station_frames(now);
        fw_app_poll(&app, now);
        Sleep(1);
    }
    return 0;
}
