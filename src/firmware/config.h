/*
 * WRF firmware – compile time configuration and limits.
 * SPDX-License-Identifier: MIT
 */
#pragma once

#define WRF_FW_VERSION "0.2.0"
#define WRF_PROTO_VERSION 2
#define WRF_BRAND "WRF"

/* Incoming command lines. The AmebaD Arduino core has a 128 byte UART RX ring
 * (CHANGELOG of the original project, 2.7.4), so commands must stay well below that. */
#define FW_CMD_LINE_MAX 96u
/* Outgoing lines; must match the FAP's WRF_LINE_MAX (256). */
#define FW_OUT_LINE_MAX 256u

#define FW_SCAN_TIMEOUT_MS   30000u /* a sweep that runs longer is aborted with SCAN:ERR */
#define FW_RSSI_PERIOD_MS    500u /* one RSSI line per period while tracking */
#define FW_RSSI_MAX_IDLE_MS  60000u /* tracking stops itself without any command (RSSI:END) */
#define FW_MAX_APS           64u
#define FW_STA_PERIOD_MS     1000u /* station scan: one STAS: status line (+ changed STA2: lines) per period */
#define WRF_FEATURES         "listap,rssi_track,sta_scan"

/* No transmit power or regulatory region changes are made by this firmware. */
