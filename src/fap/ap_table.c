/*
 * WiFi RSSI Finder – access point table. See ap_table.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "ap_table.h"

#include <string.h>

void ap_table_clear(ApTable* t) {
    memset(t, 0, sizeof(*t));
}

void ap_table_begin_scan(ApTable* t) {
    t->scan_no++;
    t->dropped = 0;
}

int ap_table_find(const ApTable* t, const uint8_t bssid[6]) {
    for(uint16_t i = 0; i < t->count; i++) {
        if(memcmp(t->e[i].ap.bssid, bssid, 6) == 0) return i;
    }
    return -1;
}

int ap_table_upsert(ApTable* t, const WrfAp* ap, uint32_t now_ms) {
    int i = ap_table_find(t, ap->bssid);
    if(i < 0) {
        if(t->count >= AP_TABLE_MAX) {
            t->dropped++;
            return -1;
        }
        i = t->count++;
        memset(&t->e[i], 0, sizeof(t->e[i]));
    }
    ApEntry* e = &t->e[i];
    /* keep a known SSID if a later frame reports it hidden */
    char prev_ssid[WRF_SSID_BUF];
    bool had_name = !e->ap.hidden && e->ap.ssid[0];
    memcpy(prev_ssid, e->ap.ssid, sizeof(prev_ssid));
    int8_t prev_pmf = e->ap.pmf;
    bool is_new = (e->seen_count == 0);

    e->ap = *ap;
    if(ap->hidden && had_name) {
        memcpy(e->ap.ssid, prev_ssid, sizeof(prev_ssid));
        e->ap.hidden = false;
    }
    if(ap->pmf < 0 && !is_new) e->ap.pmf = prev_pmf;
    e->last_seen_scan = t->scan_no;
    e->last_seen_ms = now_ms;
    if(e->seen_count < UINT16_MAX) e->seen_count++;
    return i;
}

void ap_table_expire(ApTable* t, uint32_t keep_scans) {
    if(keep_scans == 0) return;
    uint16_t w = 0;
    for(uint16_t r = 0; r < t->count; r++) {
        if(t->scan_no - t->e[r].last_seen_scan < keep_scans) {
            if(w != r) t->e[w] = t->e[r];
            w++;
        }
    }
    t->count = w;
}

static int cmp_entry(const ApEntry* a, const ApEntry* b, ApSort how) {
    switch(how) {
    case ApSortSsid: {
        int c = strcmp(a->ap.ssid, b->ap.ssid);
        if(c) return c;
        break;
    }
    case ApSortChannel:
        if(a->ap.channel != b->ap.channel) return (int)a->ap.channel - (int)b->ap.channel;
        break;
    case ApSortRssi:
    default:
        break;
    }
    /* RSSI descending, invalid last; then BSSID for a stable order */
    int ra = a->ap.rssi == WRF_RSSI_INVALID ? -1000 : a->ap.rssi;
    int rb = b->ap.rssi == WRF_RSSI_INVALID ? -1000 : b->ap.rssi;
    if(ra != rb) return rb - ra;
    return memcmp(a->ap.bssid, b->ap.bssid, 6);
}

void ap_table_sort(ApTable* t, ApSort how) {
    /* insertion sort: n <= 64, avoids qsort context issues */
    for(uint16_t i = 1; i < t->count; i++) {
        ApEntry x = t->e[i];
        int j = (int)i - 1;
        while(j >= 0 && cmp_entry(&t->e[j], &x, how) > 0) {
            t->e[j + 1] = t->e[j];
            j--;
        }
        t->e[j + 1] = x;
    }
}

uint16_t ap_table_channel_map(const ApTable* t, bool band5, ChannelCount* out, uint16_t max) {
    uint16_t n = 0;
    for(uint16_t i = 0; i < t->count; i++) {
        uint16_t ch = t->e[i].ap.channel;
        if(wrf_channel_is_5ghz(ch) != band5) continue;
        uint16_t k = 0;
        while(k < n && out[k].channel != ch) k++;
        if(k == n) {
            if(n >= max) continue;
            out[n].channel = ch;
            out[n].count = 0;
            n++;
        }
        if(out[k].count < 255) out[k].count++;
    }
    /* sort by channel */
    for(uint16_t i = 1; i < n; i++) {
        ChannelCount x = out[i];
        int j = (int)i - 1;
        while(j >= 0 && out[j].channel > x.channel) {
            out[j + 1] = out[j];
            j--;
        }
        out[j + 1] = x;
    }
    return n;
}
