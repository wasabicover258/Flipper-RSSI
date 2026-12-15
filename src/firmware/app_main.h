/*
 * WRF firmware – main state machine (platform independent).
 *
 *   IDLE --LISTAP--> SCANNING --done/timeout/STOP--> IDLE
 *   IDLE --RSSI_START--> TRACKING --RSSI_STOP/STOP/idle timeout--> IDLE
 *   IDLE --STA_START--> STATIONS --STA_STOP/STOP/idle timeout--> IDLE (STAS:END)
 *
 * The platform layer feeds received bytes and calls fw_app_poll() from its main loop.
 * Output goes through the emit callback (one complete line per call).
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "uart_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*FwEmitFn)(const char* line, void* ctx);

typedef enum {
    FwStateIdle = 0,
    FwStateScanning,
    FwStateTracking,
    FwStateStations,
} FwState;

typedef struct {
    FwState state;
    FwLineBuf lb;
    FwEmitFn emit;
    void* ctx;
    uint32_t scan_started_ms;
    uint8_t track_bssid[6];
    uint16_t track_channel;
    uint32_t track_last_emit_ms;
    uint32_t track_last_cmd_ms;
    uint32_t sta_started_ms;
    uint32_t sta_last_emit_ms;
    StaTrack sta_snap; /* copy of the radio's station table, formatted in fw_app_poll */
} FwApp;

void fw_app_init(FwApp* app, FwEmitFn emit, void* ctx);
void fw_app_rx_byte(FwApp* app, uint8_t b, uint32_t now_ms);
void fw_app_handle_line(FwApp* app, const char* line, uint32_t now_ms);
void fw_app_poll(FwApp* app, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
