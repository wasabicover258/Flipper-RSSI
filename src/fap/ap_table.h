/*
 * WiFi RSSI Finder – access point table, merged across scans by BSSID (pure C11).
 * Same SSID with different BSSIDs stays separate (mesh networks).
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AP_TABLE_MAX 64u

typedef struct {
    WrfAp ap; /* latest values */
    uint32_t last_seen_scan; /* scan number when last seen */
    uint32_t last_seen_ms;
    uint16_t seen_count;
} ApEntry;

typedef struct {
    ApEntry e[AP_TABLE_MAX];
    uint16_t count;
    uint32_t scan_no; /* incremented by ap_table_begin_scan */
    uint16_t dropped; /* APs not stored because the table was full */
} ApTable;

typedef enum {
    ApSortRssi = 0,
    ApSortSsid,
    ApSortChannel,
} ApSort;

void ap_table_clear(ApTable* t);
void ap_table_begin_scan(ApTable* t);
/* Insert or update by BSSID. Returns the index or -1 if full. */
int ap_table_upsert(ApTable* t, const WrfAp* ap, uint32_t now_ms);
int ap_table_find(const ApTable* t, const uint8_t bssid[6]);
/* Remove entries not seen during the last `keep_scans` scans (0 = keep all). */
void ap_table_expire(ApTable* t, uint32_t keep_scans);
void ap_table_sort(ApTable* t, ApSort how);

/* Channel histogram: number of APs per channel seen in the current table. */
typedef struct {
    uint16_t channel;
    uint8_t count;
} ChannelCount;
/* Fills up to max entries, sorted by channel ascending. Returns entries written. */
uint16_t ap_table_channel_map(const ApTable* t, bool band5, ChannelCount* out, uint16_t max);

#ifdef __cplusplus
}
#endif
