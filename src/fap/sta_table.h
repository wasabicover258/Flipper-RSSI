/*
 * WiFi RSSI Finder – stations observed for ONE selected AP (pure C11).
 *
 * Entries keep the order in which they were first seen (stable list positions while the
 * scan runs). Times are converted from the firmware's "ago" values to local milliseconds.
 * Bounded: STA_TABLE_MAX entries; entries unseen for STA_TABLE_MAX_AGE_MS are removed.
 *
 * Wording rules (docs/AUDIT_CLIENTS_UI.md): a passive observation never proves that a device
 * is connected right now. The assessment below only says what the headers showed.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

#define STA_TABLE_MAX        32u
#define STA_TABLE_MAX_AGE_MS 300000u /* same limit as the firmware */
#define STA_RSSI_FRESH_MS    10000u /* older RSSI values are shown as "alt", never as current */
#define STA_SEEN_RECENT_MS   60000u /* "zuletzt gesehen" older than this is marked stale */

typedef struct {
    uint8_t mac[6];
    uint8_t flags; /* WRF_STA_* */
    uint8_t last; /* WRF_STA_* of the most recent frame */
    int16_t rssi; /* WRF_RSSI_INVALID if never heard transmitting */
    uint32_t rssi_ms; /* local time of that RSSI value */
    uint32_t frames;
    uint32_t first_ms;
    uint32_t last_ms;
} StaInfo;

typedef struct {
    StaInfo e[STA_TABLE_MAX];
    uint16_t count;
    uint16_t dropped; /* station lines not stored: table full */
} StaTable;

typedef enum {
    StaAssocLikely = 0, /* data frames with the AP were seen */
    StaAssocJoin, /* authentication/association seen, no data afterwards */
    StaAssocUncertain, /* only probe frames: the device looked at the AP */
    StaAssocLeft, /* the most recent frame was a deauthentication/disassociation */
} StaAssoc;

void sta_table_clear(StaTable* t);
/* Insert or update by MAC. Returns the index or -1 if the table is full. */
int sta_table_upsert(StaTable* t, const WrfSta* s, uint32_t now_ms);
int sta_table_find(const StaTable* t, const uint8_t mac[6]);
/* Remove entries unseen for STA_TABLE_MAX_AGE_MS, keeping the order. Returns number removed. */
uint16_t sta_table_expire(StaTable* t, uint32_t now_ms);

StaAssoc sta_assess(const StaInfo* e);
/* Short label for list rows (<= 18 chars) and a long one for the detail view. */
const char* sta_assoc_short(StaAssoc a);
const char* sta_assoc_long(StaAssoc a);
/* Locally administered address bit: typical for randomized (private) MAC addresses. */
bool sta_mac_is_random(const uint8_t mac[6]);
/* True if the stored RSSI is valid and not older than STA_RSSI_FRESH_MS. */
bool sta_rssi_fresh(const StaInfo* e, uint32_t now_ms);
/* Evidence letters "DRAUPL" for display, "-" if none. out >= 7 bytes. */
void sta_flags_string(uint8_t flags, char out[7]);

#ifdef __cplusplus
}
#endif
