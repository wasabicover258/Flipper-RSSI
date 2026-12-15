/*
 * WRF firmware – line assembly, command parser and response formatting (pure C11).
 * Protocol reference: docs/PROTOCOL.md
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "wifi_scan.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- bounded line assembly ---- */
typedef struct {
    char buf[FW_CMD_LINE_MAX + 1];
    size_t len;
    bool overflow;
    uint32_t dropped;
} FwLineBuf;

void fw_line_init(FwLineBuf* lb);
/* Feed one byte. Returns true when a complete line is in lb->buf (NUL terminated).
 * Overlong lines are discarded completely and counted in lb->dropped. */
bool fw_line_feed(FwLineBuf* lb, uint8_t b);

/* ---- commands ---- */
typedef enum {
    FwCmdNone = 0, /* empty line */
    FwCmdHello,
    FwCmdCaps,
    FwCmdPing,
    FwCmdListAp,
    FwCmdRssiStart,
    FwCmdRssiStop,
    FwCmdStop,
    FwCmdUnknown,
    FwCmdBadArgs,
} FwCmdType;

typedef struct {
    FwCmdType type;
    uint8_t rounds; /* LISTAP [1..3] */
    uint8_t bssid[6]; /* RSSI_START */
    uint16_t channel; /* RSSI_START */
} FwCommand;

FwCommand fw_parse_command(const char* line);

/* ---- responses (each returns length written incl. '\n', 0 on overflow) ---- */
size_t fw_fmt_ident(char* out, size_t size);
size_t fw_fmt_caps(char* out, size_t size);
/* AP2:<idx>|<pct-encoded ssid>|<bssid>|<ch>|<sec>|<rssi>|<pmf> */
size_t fw_fmt_ap(char* out, size_t size, uint16_t idx, const WifiApRecord* ap);
/* RSSI:<bssid>|<ch>|<rssi or ->|<ms> */
size_t fw_fmt_rssi(char* out, size_t size, const uint8_t bssid[6], uint16_t ch, bool valid, int16_t rssi, uint32_t ms);
/* ERR:<verb>:<code> */
size_t fw_fmt_err(char* out, size_t size, const char* verb, const char* code);

#ifdef __cplusplus
}
#endif
