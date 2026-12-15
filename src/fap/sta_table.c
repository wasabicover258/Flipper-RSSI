/*
 * WiFi RSSI Finder – observed stations. See sta_table.h.
 * SPDX-License-Identifier: MIT
 */
#include "sta_table.h"

#include <string.h>

void sta_table_clear(StaTable* t) {
    memset(t, 0, sizeof(*t));
}

int sta_table_find(const StaTable* t, const uint8_t mac[6]) {
    for(uint16_t i = 0; i < t->count; i++)
        if(memcmp(t->e[i].mac, mac, 6) == 0) return (int)i;
    return -1;
}

int sta_table_upsert(StaTable* t, const WrfSta* s, uint32_t now) {
    int i = sta_table_find(t, s->mac);
    if(i < 0) {
        if(t->count >= STA_TABLE_MAX) {
            t->dropped++;
            return -1;
        }
        i = (int)t->count++;
        memset(&t->e[i], 0, sizeof(t->e[i]));
        memcpy(t->e[i].mac, s->mac, 6);
        t->e[i].rssi = WRF_RSSI_INVALID;
    }
    StaInfo* e = &t->e[i];
    e->flags = s->flags;
    e->last = s->last;
    e->frames = s->frames;
    e->first_ms = now - s->first_ago_ms;
    e->last_ms = now - s->last_ago_ms;
    if(s->rssi != WRF_RSSI_INVALID) {
        e->rssi = s->rssi;
        e->rssi_ms = now - s->rssi_age_ms;
    }
    return i;
}

uint16_t sta_table_expire(StaTable* t, uint32_t now) {
    uint16_t w = 0, removed = 0;
    for(uint16_t i = 0; i < t->count; i++) {
        if(now - t->e[i].last_ms >= STA_TABLE_MAX_AGE_MS) {
            removed++;
            continue;
        }
        if(w != i) t->e[w] = t->e[i];
        w++;
    }
    t->count = w;
    return removed;
}

StaAssoc sta_assess(const StaInfo* e) {
    if(e->last == WRF_STA_LEAVE) return StaAssocLeft;
    if(e->flags & (WRF_STA_DATA_TX | WRF_STA_DATA_RX)) return StaAssocLikely;
    if(e->flags & (WRF_STA_ASSOC | WRF_STA_AUTH)) return StaAssocJoin;
    return StaAssocUncertain;
}

const char* sta_assoc_short(StaAssoc a) {
    switch(a) {
    case StaAssocLikely:
        return "wahrsch. zugeordnet";
    case StaAssocJoin:
        return "Anmeldung gesehen";
    case StaAssocLeft:
        return "Abmeldung gesehen";
    default:
        return "nur beobachtet";
    }
}

const char* sta_assoc_long(StaAssoc a) {
    switch(a) {
    case StaAssocLikely:
        return "Wahrscheinlich diesem AP zugeordnet: Datenverkehr mit dieser BSSID beobachtet.";
    case StaAssocJoin:
        return "Anmeldung (Auth/Assoc) an dieser BSSID beobachtet, noch kein Datenverkehr.";
    case StaAssocLeft:
        return "Zuletzt Abmeldung (Deauth/Disassoc) zwischen Geraet und AP beobachtet.";
    default:
        return "Nur Suchanfragen (Probe) gesehen: Zuordnung unsicher.";
    }
}

bool sta_mac_is_random(const uint8_t mac[6]) {
    return (mac[0] & 0x02u) != 0;
}

bool sta_rssi_fresh(const StaInfo* e, uint32_t now) {
    return e->rssi != WRF_RSSI_INVALID && now - e->rssi_ms <= STA_RSSI_FRESH_MS;
}

void sta_flags_string(uint8_t flags, char out[7]) {
    static const char letters[] = "DRAUPL";
    size_t n = 0;
    for(int i = 0; i < 6; i++)
        if(flags & (1u << i)) out[n++] = letters[i];
    if(n == 0) out[n++] = '-';
    out[n] = '\0';
}
