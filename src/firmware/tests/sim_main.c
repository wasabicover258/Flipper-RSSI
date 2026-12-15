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
#include <windows.h>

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
        fw_app_poll(&app, now);
        Sleep(1);
    }
    return 0;
}
