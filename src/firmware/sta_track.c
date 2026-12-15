/*
 * WRF firmware – passive station observation. See sta_track.h.
 * SPDX-License-Identifier: MIT
 */
#include "sta_track.h"

#include <string.h>

#define FC_TYPE(fc0)    (((fc0) >> 2) & 3u)
#define FC_SUBTYPE(fc0) (((fc0) >> 4) & 15u)
#define TYPE_MGMT       0u
#define TYPE_CTRL       1u
#define TYPE_DATA       2u

void sta_track_init(StaTrack* t, const uint8_t bssid[6]) {
    memset(t, 0, sizeof(*t));
    memcpy(t->bssid, bssid, 6);
}

static bool is_group(const uint8_t* a) {
    return (a[0] & 1u) != 0;
}

static bool is_zero(const uint8_t* a) {
    static const uint8_t z[6] = {0};
    return memcmp(a, z, 6) == 0;
}

static bool eq(const uint8_t* a, const uint8_t* b) {
    return memcmp(a, b, 6) == 0;
}

static StaEntry* find_or_add(StaTrack* t, const uint8_t* mac, uint32_t now, bool* dropped) {
    *dropped = false;
    for(uint16_t i = 0; i < t->count; i++)
        if(eq(t->e[i].mac, mac)) return &t->e[i];
    StaEntry* slot = NULL;
    if(t->count < STA_TRACK_MAX) {
        slot = &t->e[t->count++];
    } else {
        /* full: reuse the entry unseen for the longest time, if it is old enough */
        StaEntry* oldest = &t->e[0];
        for(uint16_t i = 1; i < t->count; i++)
            if(now - t->e[i].last_ms > now - oldest->last_ms) oldest = &t->e[i];
        if(now - oldest->last_ms >= STA_TRACK_EVICT_MS) slot = oldest;
    }
    if(!slot) {
        t->full_drops++;
        *dropped = true;
        return NULL;
    }
    memset(slot, 0, sizeof(*slot));
    memcpy(slot->mac, mac, 6);
    slot->first_ms = now;
    return slot;
}

static StaFrameResult note(StaTrack* t, const uint8_t* sta, uint8_t ev, bool sta_is_tx, int8_t rssi, uint32_t now) {
    if(is_group(sta) || is_zero(sta) || eq(sta, t->bssid)) {
        t->frames_ignored++;
        return StaFrameBssOnly;
    }
    bool dropped;
    StaEntry* e = find_or_add(t, sta, now, &dropped);
    if(!e) return StaFrameDropped;
    e->flags |= ev;
    e->last = ev;
    e->frames++;
    e->last_ms = now;
    if(sta_is_tx) {
        e->rssi = rssi;
        e->rssi_valid = true;
        e->rssi_ms = now;
    }
    e->dirty = true;
    return StaFrameStation;
}

StaFrameResult sta_track_frame(StaTrack* t, const uint8_t* f, size_t len, int8_t rssi, uint32_t now) {
    t->frames_all++;
    if(!f || len < 24) return StaFrameIgnored; /* need addr1..addr3 */
    uint8_t fc0 = f[0], fc1 = f[1];
    if((fc0 & 3u) != 0) return StaFrameIgnored; /* protocol version must be 0 */
    uint8_t type = FC_TYPE(fc0), sub = FC_SUBTYPE(fc0);
    bool to_ds = (fc1 & 1u) != 0, from_ds = (fc1 & 2u) != 0;
    const uint8_t* a1 = f + 4;
    const uint8_t* a2 = f + 10;
    const uint8_t* a3 = f + 16;
    const uint8_t* B = t->bssid;

    if(type == TYPE_DATA) {
        if(to_ds && !from_ds) {
            if(!eq(a1, B)) return StaFrameIgnored;
            t->frames_bss++;
            return note(t, a2, STA_EV_DATA_TX, true, rssi, now);
        }
        if(from_ds && !to_ds) {
            if(!eq(a2, B)) return StaFrameIgnored;
            t->frames_bss++;
            return note(t, a1, STA_EV_DATA_RX, false, rssi, now);
        }
        /* ad-hoc (no DS bits) or WDS (both): no reliable station/AP relation */
        if(eq(a1, B) || eq(a2, B) || eq(a3, B)) {
            t->frames_bss++;
            t->frames_ignored++;
            return StaFrameBssOnly;
        }
        return StaFrameIgnored;
    }
    if(type != TYPE_MGMT) return StaFrameIgnored; /* control frames carry no BSSID */

    /* management frames: addr3 is the BSSID */
    if(!eq(a3, B)) return StaFrameIgnored;
    t->frames_bss++;
    uint8_t ev;
    switch(sub) {
    case 0: /* assoc req */
    case 1: /* assoc resp */
    case 2: /* reassoc req */
    case 3: /* reassoc resp */
        ev = STA_EV_ASSOC;
        break;
    case 4: /* probe req */
    case 5: /* probe resp */
        ev = STA_EV_PROBE;
        break;
    case 11: /* auth */
        ev = STA_EV_AUTH;
        break;
    case 10: /* disassoc */
    case 12: /* deauth */
        ev = STA_EV_LEAVE;
        break;
    default: /* beacon, action, ...: AP only or not conclusive */
        t->frames_ignored++;
        return StaFrameBssOnly;
    }
    if(eq(a2, B)) return note(t, a1, ev, false, rssi, now); /* AP -> station */
    if(eq(a1, B) || (is_group(a1) && ev == STA_EV_PROBE)) return note(t, a2, ev, true, rssi, now); /* station -> AP */
    t->frames_ignored++;
    return StaFrameBssOnly;
}

uint16_t sta_track_expire(StaTrack* t, uint32_t now) {
    uint16_t removed = 0, w = 0;
    for(uint16_t i = 0; i < t->count; i++) {
        if(now - t->e[i].last_ms >= STA_TRACK_MAX_AGE_MS) {
            removed++;
            continue;
        }
        if(w != i) t->e[w] = t->e[i];
        w++;
    }
    t->count = w;
    return removed;
}

char sta_ev_letter(uint8_t ev) {
    switch(ev) {
    case STA_EV_DATA_TX:
        return 'D';
    case STA_EV_DATA_RX:
        return 'R';
    case STA_EV_ASSOC:
        return 'A';
    case STA_EV_AUTH:
        return 'U';
    case STA_EV_PROBE:
        return 'P';
    case STA_EV_LEAVE:
        return 'L';
    default:
        return '-';
    }
}

void sta_ev_string(uint8_t flags, char out[7]) {
    static const uint8_t order[6] = {STA_EV_DATA_TX, STA_EV_DATA_RX, STA_EV_ASSOC, STA_EV_AUTH, STA_EV_PROBE, STA_EV_LEAVE};
    size_t n = 0;
    for(int i = 0; i < 6; i++)
        if(flags & order[i]) out[n++] = sta_ev_letter(order[i]);
    if(n == 0) out[n++] = '-';
    out[n] = '\0';
}
