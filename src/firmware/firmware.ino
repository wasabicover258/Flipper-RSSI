/*
 * WRF firmware – Arduino entry point for the BW16 / RTL8720DN (Realtek AmebaD package 3.1.7,
 * board "Ai-Thinker BW16"). Build: see docs/FIRMWARE.md. Do NOT flash without docs/RECOVERY.md.
 *
 * UART: listens on BOTH
 *   Serial  = LOG UART PA7/PA8, wired to the board's USB-C CH340 (flasher page)
 *   Serial1 = LP UART PB1 (TX) / PB2 (RX) (variant.h:118-119)
 * and answers on the port the last command came from. Which of them reaches the Flipper
 * header on the 5Ghost board is NOT verified (delfyRTL, the predecessor, uses Serial1).
 *
 * Diagnostic lines start with '#' and go to Serial (USB) only; the FAP ignores unknown lines anyway.
 *
 * SPDX-License-Identifier: MIT
 */
#include "app_main.h"
#include "config.h"
#include "wifi_scan.h"

static FwApp g_app;
static FwLineBuf g_lb_log;
static FwLineBuf g_lb_one;
static Stream* g_reply = &Serial1;

static void emit(const char* line, void* ctx) {
    (void)ctx;
    g_reply->print(line);
}

static void pump(Stream& port, FwLineBuf* lb) {
    while(port.available() > 0) {
        int c = port.read();
        if(c < 0) break;
        if(fw_line_feed(lb, (uint8_t)c)) {
            g_reply = &port;
            fw_app_handle_line(&g_app, lb->buf, millis());
        }
    }
}

static FwState g_prev_state = FwStateIdle;

void setup() {
    Serial.begin(115200);
    Serial1.begin(115200);
    fw_line_init(&g_lb_log);
    fw_line_init(&g_lb_one);
    fw_app_init(&g_app, emit, NULL);
    bool ok = wifi_backend_init();
    Serial.print("\n# WRF firmware " WRF_FW_VERSION " ready, radio=");
    Serial.print(ok ? "ok" : "FAIL");
    Serial.print(", commands on Serial (USB) and Serial1 (PB1/PB2), 115200 baud\n");
}

void loop() {
    pump(Serial1, &g_lb_one);
    pump(Serial, &g_lb_log);
    fw_app_poll(&g_app, millis());
    if(g_prev_state == FwStateScanning && g_app.state != FwStateScanning) {
        Serial.print("# sweep finished, channels refused by driver: ");
        Serial.print((int)wifi_backend_rejected_channels());
        Serial.print("\n");
    }
    g_prev_state = g_app.state;
    delay(1);
}
