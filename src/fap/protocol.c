/*
 * WiFi RSSI Finder – UART line protocol parser. See protocol.h.
 * Clean implementation; field layout documented in docs/PHASE0_AUDIT.md / docs/PROTOCOL.md.
 * Avoids strtok/strcat (disabled in official Flipper firmware).
 *
 * SPDX-License-Identifier: MIT
 */
#include "protocol.h"

#include <stdio.h>
#include <string.h>

/* Realtek security bitmask bits as used by the original firmware (audit §5). */
#define SEC_WEP    0x00000001u
#define SEC_TKIP   0x00000002u
#define SEC_AES    0x00000004u
#define SEC_SHARED 0x00008000u
#define SEC_WPA    0x00200000u
#define SEC_WPA2   0x00400000u
#define SEC_WPA3   0x00800000u

#define MAX_FIELDS 12

typedef struct {
    const char* p;
    size_t n;
} Span;

static bool starts_with(const char* s, size_t len, const char* prefix) {
    size_t pl = strlen(prefix);
    return len >= pl && memcmp(s, prefix, pl) == 0;
}

static int hexval(char c) {
    if(c >= '0' && c <= '9') return c - '0';
    if(c >= 'a' && c <= 'f') return c - 'a' + 10;
    if(c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Strict decimal integer, optional leading '-', no whitespace, bounded. */
static bool parse_int(Span s, long min, long max, long* out) {
    if(s.n == 0 || s.n > 11) return false;
    size_t i = 0;
    bool neg = false;
    if(s.p[0] == '-') {
        neg = true;
        i = 1;
        if(s.n == 1) return false;
    }
    long v = 0;
    for(; i < s.n; i++) {
        char c = s.p[i];
        if(c < '0' || c > '9') return false;
        v = v * 10 + (c - '0');
        if(v > 2147483647L) return false;
    }
    if(neg) v = -v;
    if(v < min || v > max) return false;
    *out = v;
    return true;
}

static bool parse_u32(Span s, uint32_t* out) {
    if(s.n == 0 || s.n > 10) return false;
    unsigned long long v = 0;
    for(size_t i = 0; i < s.n; i++) {
        char c = s.p[i];
        if(c < '0' || c > '9') return false;
        v = v * 10u + (unsigned)(c - '0');
    }
    if(v > 0xFFFFFFFFull) return false;
    *out = (uint32_t)v;
    return true;
}

bool wrf_parse_mac(const char* s, size_t len, uint8_t mac[6]) {
    if(!s) return false;
    if(len == 17) {
        for(int i = 0; i < 6; i++) {
            int hi = hexval(s[i * 3]);
            int lo = hexval(s[i * 3 + 1]);
            if(hi < 0 || lo < 0) return false;
            if(i < 5 && s[i * 3 + 2] != ':' && s[i * 3 + 2] != '-') return false;
            mac[i] = (uint8_t)((hi << 4) | lo);
        }
        return true;
    }
    if(len == 12) {
        for(int i = 0; i < 6; i++) {
            int hi = hexval(s[i * 2]);
            int lo = hexval(s[i * 2 + 1]);
            if(hi < 0 || lo < 0) return false;
            mac[i] = (uint8_t)((hi << 4) | lo);
        }
        return true;
    }
    return false;
}

void wrf_format_mac(const uint8_t mac[6], char out[18]) {
    static const char hx[] = "0123456789ABCDEF";
    for(int i = 0; i < 6; i++) {
        out[i * 3] = hx[mac[i] >> 4];
        out[i * 3 + 1] = hx[mac[i] & 0xF];
        out[i * 3 + 2] = (i < 5) ? ':' : '\0';
    }
}

void wrf_format_mac12(const uint8_t mac[6], char out[13]) {
    static const char hx[] = "0123456789ABCDEF";
    for(int i = 0; i < 6; i++) {
        out[i * 2] = hx[mac[i] >> 4];
        out[i * 2 + 1] = hx[mac[i] & 0xF];
    }
    out[12] = '\0';
}

/* Copy SSID bytes into a printable buffer. If pct_decode, "%XX" sequences are decoded first.
 * Returns false if longer than 32 bytes after decoding. */
static bool copy_ssid(Span s, bool pct_decode, char out[WRF_SSID_BUF]) {
    size_t o = 0;
    for(size_t i = 0; i < s.n; i++) {
        unsigned char c = (unsigned char)s.p[i];
        if(pct_decode && c == '%') {
            if(i + 2 >= s.n) return false;
            int hi = hexval(s.p[i + 1]);
            int lo = hexval(s.p[i + 2]);
            if(hi < 0 || lo < 0) return false;
            c = (unsigned char)((hi << 4) | lo);
            i += 2;
        }
        if(o >= WRF_SSID_MAX) return false;
        out[o++] = (c >= 0x20 && c < 0x7f) ? (char)c : '?';
    }
    out[o] = '\0';
    return true;
}

static size_t split(const char* s, size_t len, char sep, Span* f, size_t max) {
    size_t n = 0;
    size_t start = 0;
    for(size_t i = 0; i <= len; i++) {
        if(i == len || s[i] == sep) {
            if(n == max) return max + 1; /* too many fields */
            f[n].p = s + start;
            f[n].n = i - start;
            n++;
            start = i + 1;
        }
    }
    return n;
}

static void copy_bounded(Span s, char* out, size_t size) {
    size_t n = s.n < size - 1 ? s.n : size - 1;
    for(size_t i = 0; i < n; i++) {
        char c = s.p[i];
        out[i] = (c >= 0x20 && c < 0x7f) ? c : '?';
    }
    out[n] = '\0';
}

/* IDENT:k=v;k=v;... – unknown keys are ignored, values are truncated to buffer size. */
static WrfLineType parse_ident(const char* s, size_t len, WrfIdent* id) {
    memset(id, 0, sizeof(*id));
    id->proto = -1;
    size_t i = 0;
    while(i < len) {
        size_t end = i;
        while(end < len && s[end] != ';') end++;
        size_t eq = i;
        while(eq < end && s[eq] != '=') eq++;
        if(eq < end) {
            Span k = {s + i, eq - i};
            Span v = {s + eq + 1, end - eq - 1};
            if(k.n == 5 && memcmp(k.p, "brand", 5) == 0) {
                copy_bounded(v, id->brand, sizeof(id->brand));
            } else if(k.n == 2 && memcmp(k.p, "fw", 2) == 0) {
                copy_bounded(v, id->fw, sizeof(id->fw));
            } else if(k.n == 5 && memcmp(k.p, "proto", 5) == 0) {
                long p;
                if(parse_int(v, 0, 999, &p)) id->proto = (int)p;
            } else if(k.n == 4 && memcmp(k.p, "caps", 4) == 0) {
                copy_bounded(v, id->caps, sizeof(id->caps));
            } else if(k.n == 4 && memcmp(k.p, "feat", 4) == 0) {
                copy_bounded(v, id->feat, sizeof(id->feat));
            }
        }
        i = end + 1;
    }
    if(id->brand[0] == '\0' && id->fw[0] == '\0') return WrfLineMalformed;
    return WrfLineIdent;
}

/*
 * AP:idx|ssid|bssid|ch|security|rssi[|pmf]
 * The original firmware does not escape the SSID, so a '|' inside the SSID would
 * shift fields. We therefore take idx from the left and the fixed fields from the
 * right; everything in between is the SSID. With pct_decode (wrf/2) the SSID is
 * percent-encoded and cannot contain '|'.
 */
static bool try_ap_layout(const char* s, size_t len, size_t tail, bool pct, WrfAp* ap) {
    /* find first '|' (end of idx) */
    size_t first = 0;
    while(first < len && s[first] != '|') first++;
    if(first == len) return false;
    long idx;
    if(!parse_int((Span){s, first}, 0, 65535, &idx)) return false;

    /* find `tail` separators from the right */
    Span t[7];
    size_t end = len;
    size_t pos = len;
    for(size_t k = 0; k < tail; k++) {
        while(pos > first + 1 && s[pos - 1] != '|') pos--;
        if(pos <= first + 1) return false;
        t[tail - 1 - k].p = s + pos;
        t[tail - 1 - k].n = end - pos;
        pos--; /* skip '|' */
        end = pos;
    }
    Span ssid = {s + first + 1, end - (first + 1)};
    if(end < first + 1) return false;

    /* t[0]=bssid t[1]=ch t[2]=security t[3]=rssi [t[4]=pmf] */
    if(!wrf_parse_mac(t[0].p, t[0].n, ap->bssid)) return false;
    long ch;
    if(!parse_int(t[1], 1, 196, &ch)) return false;
    uint32_t sec;
    if(!parse_u32(t[2], &sec)) return false;
    long rssi;
    if(!parse_int(t[3], -200, 50, &rssi)) return false;
    long pmf = -1;
    if(tail == 5) {
        if(t[4].n == 0) {
            pmf = -1;
        } else if(!parse_int(t[4], 0, 9, &pmf)) {
            return false;
        }
        if(pmf > 2) pmf = 2;
    }
    if(!copy_ssid(ssid, pct, ap->ssid)) return false;
    ap->hidden = (ssid.n == 0);
    ap->channel = (uint16_t)ch;
    ap->security = sec;
    /* Plausible receive range; anything else (e.g. 0 or positive) is not a measurement. */
    ap->rssi = (rssi <= -1 && rssi >= -120) ? (int16_t)rssi : WRF_RSSI_INVALID;
    ap->pmf = (int8_t)pmf;
    return true;
}

static WrfLineType parse_ap(const char* s, size_t len, bool pct, WrfAp* ap) {
    memset(ap, 0, sizeof(*ap));
    if(try_ap_layout(s, len, 5, pct, ap)) return WrfLineAp;
    memset(ap, 0, sizeof(*ap));
    if(try_ap_layout(s, len, 4, pct, ap)) return WrfLineAp; /* legacy 6-field firmware */
    return WrfLineMalformed;
}

/* wrf/2: RSSI:<bssid>|<ch>|<rssi or ->|<ms> */
static WrfLineType parse_rssi(const char* s, size_t len, WrfRssi* r) {
    Span f[MAX_FIELDS];
    size_t n = split(s, len, '|', f, MAX_FIELDS);
    memset(r, 0, sizeof(*r));
    if(n < 3 || n > MAX_FIELDS) return WrfLineMalformed;
    if(!wrf_parse_mac(f[0].p, f[0].n, r->bssid)) return WrfLineMalformed;
    long ch;
    if(!parse_int(f[1], 1, 196, &ch)) return WrfLineMalformed;
    r->channel = (uint16_t)ch;
    if(f[2].n == 1 && f[2].p[0] == '-') {
        r->rssi = WRF_RSSI_INVALID;
    } else {
        long v;
        if(!parse_int(f[2], -200, 50, &v)) return WrfLineMalformed;
        r->rssi = (v <= -1 && v >= -120) ? (int16_t)v : WRF_RSSI_INVALID;
    }
    if(n >= 4) {
        uint32_t ms;
        if(parse_u32(f[3], &ms)) r->fw_ms = ms;
    }
    return WrfLineRssi;
}

uint8_t wrf_sta_flag(char c) {
    switch(c) {
    case 'D':
        return WRF_STA_DATA_TX;
    case 'R':
        return WRF_STA_DATA_RX;
    case 'A':
        return WRF_STA_ASSOC;
    case 'U':
        return WRF_STA_AUTH;
    case 'P':
        return WRF_STA_PROBE;
    case 'L':
        return WRF_STA_LEAVE;
    default:
        return 0;
    }
}

static bool is_dash(Span s) {
    return s.n == 1 && s.p[0] == '-';
}

/* STA2:<mac>|<flags>|<last>|<rssi or ->|<rssi_age_ms or ->|<frames>|<first_ago_ms>|<last_ago_ms> */
static WrfLineType parse_sta(const char* s, size_t len, WrfSta* st) {
    Span f[MAX_FIELDS];
    size_t n = split(s, len, '|', f, MAX_FIELDS);
    memset(st, 0, sizeof(*st));
    if(n != 8) return WrfLineMalformed;
    if(!wrf_parse_mac(f[0].p, f[0].n, st->mac)) return WrfLineMalformed;
    if(st->mac[0] & 1u) return WrfLineMalformed; /* a station is never a group address */
    if(f[1].n == 0 || f[1].n > 6) return WrfLineMalformed;
    if(!is_dash(f[1])) {
        for(size_t i = 0; i < f[1].n; i++) {
            uint8_t b = wrf_sta_flag(f[1].p[i]);
            if(!b || (st->flags & b)) return WrfLineMalformed; /* unknown or repeated letter */
            st->flags |= b;
        }
    }
    if(f[2].n != 1) return WrfLineMalformed;
    if(f[2].p[0] != '-') {
        st->last = wrf_sta_flag(f[2].p[0]);
        if(!st->last || !(st->flags & st->last)) return WrfLineMalformed;
    }
    if(is_dash(f[3]) != is_dash(f[4])) return WrfLineMalformed;
    if(is_dash(f[3])) {
        st->rssi = WRF_RSSI_INVALID;
    } else {
        long v;
        uint32_t age;
        if(!parse_int(f[3], -200, 50, &v) || !parse_u32(f[4], &age)) return WrfLineMalformed;
        st->rssi = (v <= -1 && v >= -120) ? (int16_t)v : WRF_RSSI_INVALID;
        st->rssi_age_ms = age;
    }
    if(!parse_u32(f[5], &st->frames) || !parse_u32(f[6], &st->first_ago_ms) || !parse_u32(f[7], &st->last_ago_ms))
        return WrfLineMalformed;
    if(st->last_ago_ms > st->first_ago_ms || st->frames == 0) return WrfLineMalformed;
    return WrfLineSta;
}

/* STAS:<bssid>|<ch>|<stations>|<frames_all>|<frames_bss>|<full_drops>|<elapsed_ms> */
static WrfLineType parse_sta_status(const char* s, size_t len, WrfStaStatus* st) {
    Span f[MAX_FIELDS];
    size_t n = split(s, len, '|', f, MAX_FIELDS);
    memset(st, 0, sizeof(*st));
    if(n != 7) return WrfLineMalformed;
    if(!wrf_parse_mac(f[0].p, f[0].n, st->bssid)) return WrfLineMalformed;
    long ch, cnt;
    if(!parse_int(f[1], 1, 196, &ch) || !parse_int(f[2], 0, 1000, &cnt)) return WrfLineMalformed;
    st->channel = (uint16_t)ch;
    st->stations = (uint16_t)cnt;
    if(!parse_u32(f[3], &st->frames_all) || !parse_u32(f[4], &st->frames_bss) || !parse_u32(f[5], &st->full_drops) ||
       !parse_u32(f[6], &st->elapsed_ms))
        return WrfLineMalformed;
    return WrfLineStaStatus;
}

/* official 5Ghost firmware: RADAR:<rssi>|<pkts>|<age_ms> (Signal Radar, 10 Hz per target) */
static WrfLineType parse_radar(const char* s, size_t len, WrfRadar* r) {
    Span f[MAX_FIELDS];
    size_t n = split(s, len, '|', f, MAX_FIELDS);
    memset(r, 0, sizeof(*r));
    if(n != 3) return WrfLineMalformed;
    long rssi, pkts;
    uint32_t age;
    if(!parse_int(f[0], -127, 0, &rssi)) return WrfLineMalformed;
    if(!parse_int(f[1], 0, 65535, &pkts)) return WrfLineMalformed;
    if(!parse_u32(f[2], &age) || age > 600000u) return WrfLineMalformed;
    r->pkts = (uint16_t)pkts;
    r->age_ms = age;
    /* A real hit needs frames and a plausible level; otherwise it is "no value",
     * never 0 dBm. Mirror the firmware's own guard (pkts>0 => rssi in -115..-1). */
    if(pkts > 0 && rssi <= -1 && rssi >= -115) {
        r->rssi = (int16_t)rssi;
    } else {
        r->rssi = WRF_RSSI_INVALID;
    }
    return WrfLineRadar;
}

/* official 5Ghost firmware: STA:<idx>|<mac>|<rssi>|<frames> (one STASCAN station row) */
static WrfLineType parse_sta_scan(const char* s, size_t len, WrfStaScan* st) {
    Span f[MAX_FIELDS];
    size_t n = split(s, len, '|', f, MAX_FIELDS);
    memset(st, 0, sizeof(*st));
    if(n != 4) return WrfLineMalformed;
    long idx;
    if(!parse_int(f[0], 0, 65535, &idx)) return WrfLineMalformed;
    st->idx = (uint16_t)idx;
    if(!wrf_parse_mac(f[1].p, f[1].n, st->mac)) return WrfLineMalformed;
    if(st->mac[0] & 1u) return WrfLineMalformed; /* a station is never a group address */
    long rssi;
    if(is_dash(f[2])) {
        st->rssi = WRF_RSSI_INVALID;
    } else if(parse_int(f[2], -200, 50, &rssi)) {
        st->rssi = (rssi <= -1 && rssi >= -120) ? (int16_t)rssi : WRF_RSSI_INVALID;
    } else {
        return WrfLineMalformed;
    }
    if(!parse_u32(f[3], &st->frames)) return WrfLineMalformed;
    return WrfLineStaScan;
}

WrfLineType wrf_parse_line(const char* line, WrfLine* out) {
    if(!line || !out) return WrfLineMalformed;
    memset(out, 0, sizeof(*out));
    size_t len = 0; /* bounded strlen; strnlen is disabled in official firmware */
    while(len <= WRF_LINE_MAX && line[len]) len++;
    if(len > WRF_LINE_MAX) return (out->type = WrfLineMalformed);
    while(len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) len--;

    WrfLineType t = WrfLineUnknown;
    if(starts_with(line, len, "IDENT:")) {
        t = parse_ident(line + 6, len - 6, &out->u.ident);
    } else if(starts_with(line, len, "APX:")) {
        t = WrfLineApExt;
    } else if(starts_with(line, len, "AP2:")) {
        /* wrf/2: same layout as AP:, SSID percent-encoded */
        t = parse_ap(line + 4, len - 4, true, &out->u.ap);
    } else if(starts_with(line, len, "AP:")) {
        t = parse_ap(line + 3, len - 3, false, &out->u.ap);
    } else if(len == 7 && starts_with(line, len, "SCAN:OK")) {
        t = WrfLineScanOk;
    } else if(starts_with(line, len, "SCAN:ERR")) {
        copy_bounded((Span){line + 8, len - 8}, out->u.error, WRF_ERR_MAX);
        t = WrfLineScanErr;
    } else if(starts_with(line, len, "RSSI:END")) {
        t = WrfLineRssiEnd;
    } else if(starts_with(line, len, "RSSI:")) {
        t = parse_rssi(line + 5, len - 5, &out->u.rssi);
    } else if(len == 8 && starts_with(line, len, "STAS:END")) {
        t = WrfLineStaEnd;
    } else if(starts_with(line, len, "STAS:")) {
        t = parse_sta_status(line + 5, len - 5, &out->u.sta_status);
    } else if(starts_with(line, len, "STA2:")) {
        t = parse_sta(line + 5, len - 5, &out->u.sta);
    } else if(starts_with(line, len, "RADAR:")) {
        t = parse_radar(line + 6, len - 6, &out->u.radar);
    } else if(len == 6 && starts_with(line, len, "STA:OK")) {
        t = WrfLineStaScanOk;
    } else if(starts_with(line, len, "STAT:")) {
        t = WrfLineUnknown; /* STASCAN diagnostic line – ignored like the official FAP */
    } else if(starts_with(line, len, "STA:")) {
        t = parse_sta_scan(line + 4, len - 4, &out->u.sta_scan);
    } else if(len == 4 && starts_with(line, len, "PONG")) {
        t = WrfLinePong;
    } else if(starts_with(line, len, "ERR:")) {
        copy_bounded((Span){line + 4, len - 4}, out->u.error, WRF_ERR_MAX);
        t = WrfLineError;
    }
    out->type = t;
    return t;
}

bool wrf_ident_has_feat(const WrfIdent* id, const char* word) {
    if(!id || !word) return false;
    size_t wl = strlen(word);
    const char* p = id->feat;
    while(*p) {
        const char* e = p;
        while(*e && *e != ',') e++;
        if((size_t)(e - p) == wl && memcmp(p, word, wl) == 0) return true;
        p = *e ? e + 1 : e;
    }
    return false;
}

bool wrf_ident_has_cap(const WrfIdent* id, char letter) {
    if(!id || letter == '\0') return false;
    for(const char* p = id->caps; *p; p++) {
        if(*p == letter) return true;
    }
    return false;
}

const char* wrf_security_label(uint32_t s) {
    if(s == 0) return "OPEN";
    if(s & SEC_WPA3) return (s & SEC_WPA2) ? "WPA2/3" : "WPA3";
    if(s & SEC_WPA2) return (s & SEC_WPA) ? "WPA/2" : "WPA2";
    if(s & SEC_WPA) return "WPA";
    if(s & (SEC_WEP | SEC_SHARED)) return "WEP";
    if(s & (SEC_AES | SEC_TKIP)) return "ENC";
    return "?";
}

size_t wrf_cmd_rssi_start(char* buf, size_t size, const uint8_t bssid[6], uint16_t channel) {
    char mac[18];
    wrf_format_mac(bssid, mac);
    int n = snprintf(buf, size, "RSSI_START %s %u\n", mac, (unsigned)channel);
    if(n < 0 || (size_t)n >= size) return 0;
    return (size_t)n;
}

size_t wrf_cmd_sta_start(char* buf, size_t size, const uint8_t bssid[6], uint16_t channel) {
    char mac[18];
    wrf_format_mac(bssid, mac);
    int n = snprintf(buf, size, "STA_START %s %u\n", mac, (unsigned)channel);
    if(n < 0 || (size_t)n >= size) return 0;
    return (size_t)n;
}

size_t wrf_cmd_radar(char* buf, size_t size, char kind, const uint8_t mac[6], uint16_t channel) {
    if(kind != 'W' && kind != 'S') return 0;
    char m[13];
    wrf_format_mac12(mac, m);
    int n = snprintf(buf, size, "RADAR %c %s %u\n", kind, m, (unsigned)channel);
    if(n < 0 || (size_t)n >= size) return 0;
    return (size_t)n;
}

size_t wrf_cmd_stascan(char* buf, size_t size, const uint8_t bssid[6], uint16_t channel) {
    char m[13];
    wrf_format_mac12(bssid, m);
    int n = snprintf(buf, size, "STASCAN %s %u 8\n", m, (unsigned)channel);
    if(n < 0 || (size_t)n >= size) return 0;
    return (size_t)n;
}
