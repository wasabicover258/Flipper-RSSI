/*
 * WRF firmware – line assembly, command parser and response formatting.
 * SPDX-License-Identifier: MIT
 */
#include "uart_protocol.h"

#include <stdio.h>
#include <string.h>

void fw_line_init(FwLineBuf* lb) {
    memset(lb, 0, sizeof(*lb));
}

bool fw_line_feed(FwLineBuf* lb, uint8_t b) {
    if(b == '\r') return false;
    if(b == '\n') {
        bool ok = !lb->overflow;
        lb->buf[ok ? lb->len : 0] = '\0';
        lb->len = 0;
        lb->overflow = false;
        return ok;
    }
    if(lb->overflow) return false;
    if(lb->len >= FW_CMD_LINE_MAX || b < 0x20 || b > 0x7e) {
        /* overlong or binary garbage: drop the whole line */
        lb->overflow = true;
        lb->dropped++;
        lb->len = 0;
        return false;
    }
    lb->buf[lb->len++] = (char)b;
    return false;
}

static int hexval(char c) {
    if(c >= '0' && c <= '9') return c - '0';
    if(c >= 'a' && c <= 'f') return c - 'a' + 10;
    if(c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool parse_mac(const char* s, size_t n, uint8_t m[6]) {
    if(n == 17) {
        for(int i = 0; i < 6; i++) {
            int hi = hexval(s[i * 3]), lo = hexval(s[i * 3 + 1]);
            if(hi < 0 || lo < 0) return false;
            if(i < 5 && s[i * 3 + 2] != ':') return false;
            m[i] = (uint8_t)(hi << 4 | lo);
        }
        return true;
    }
    if(n == 12) {
        for(int i = 0; i < 6; i++) {
            int hi = hexval(s[i * 2]), lo = hexval(s[i * 2 + 1]);
            if(hi < 0 || lo < 0) return false;
            m[i] = (uint8_t)(hi << 4 | lo);
        }
        return true;
    }
    return false;
}

static bool parse_uint(const char* s, size_t n, unsigned max, unsigned* out) {
    if(n == 0 || n > 5) return false;
    unsigned v = 0;
    for(size_t i = 0; i < n; i++) {
        if(s[i] < '0' || s[i] > '9') return false;
        v = v * 10u + (unsigned)(s[i] - '0');
    }
    if(v > max) return false;
    *out = v;
    return true;
}

/* split on single spaces, max 4 tokens */
static size_t tokenize(const char* line, const char* tok[4], size_t len[4]) {
    size_t n = 0;
    const char* p = line;
    while(*p) {
        while(*p == ' ') p++;
        if(!*p) break;
        if(n == 4) return 5;
        tok[n] = p;
        while(*p && *p != ' ') p++;
        len[n] = (size_t)(p - tok[n]);
        n++;
    }
    return n;
}

static bool tok_is(const char* t, size_t n, const char* word) {
    return strlen(word) == n && memcmp(t, word, n) == 0;
}

FwCommand fw_parse_command(const char* line) {
    FwCommand c;
    memset(&c, 0, sizeof(c));
    const char* tok[4];
    size_t len[4];
    size_t n = tokenize(line, tok, len);
    if(n == 0) {
        c.type = FwCmdNone;
        return c;
    }
    if(n > 4) {
        c.type = FwCmdBadArgs;
        return c;
    }
    if(tok_is(tok[0], len[0], "HELLO") || tok_is(tok[0], len[0], "IDENT")) {
        c.type = n == 1 ? FwCmdHello : FwCmdBadArgs;
    } else if(tok_is(tok[0], len[0], "CAPS")) {
        c.type = n == 1 ? FwCmdCaps : FwCmdBadArgs;
    } else if(tok_is(tok[0], len[0], "PING")) {
        c.type = n == 1 ? FwCmdPing : FwCmdBadArgs;
    } else if(tok_is(tok[0], len[0], "STOP")) {
        c.type = n == 1 ? FwCmdStop : FwCmdBadArgs;
    } else if(tok_is(tok[0], len[0], "RSSI_STOP")) {
        c.type = n == 1 ? FwCmdRssiStop : FwCmdBadArgs;
    } else if(tok_is(tok[0], len[0], "LISTAP")) {
        unsigned r = 1;
        if(n > 2 || (n == 2 && (!parse_uint(tok[1], len[1], 3, &r) || r < 1))) {
            c.type = FwCmdBadArgs;
        } else {
            c.type = FwCmdListAp;
            c.rounds = (uint8_t)r;
        }
    } else if(tok_is(tok[0], len[0], "STA_STOP")) {
        c.type = n == 1 ? FwCmdStaStop : FwCmdBadArgs;
    } else if(tok_is(tok[0], len[0], "RSSI_START") || tok_is(tok[0], len[0], "STA_START")) {
        unsigned ch;
        bool sta = tok_is(tok[0], len[0], "STA_START");
        if(n != 3 || !parse_mac(tok[1], len[1], c.bssid) || !parse_uint(tok[2], len[2], 196, &ch) || ch < 1 ||
           (sta && (c.bssid[0] & 1u))) { /* a BSSID is never a group address */
            c.type = FwCmdBadArgs;
        } else {
            c.type = sta ? FwCmdStaStart : FwCmdRssiStart;
            c.channel = (uint16_t)ch;
        }
    } else {
        c.type = FwCmdUnknown;
    }
    return c;
}

static size_t finish(int n, size_t size) {
    if(n < 0 || (size_t)n >= size) return 0;
    return (size_t)n;
}

size_t fw_fmt_ident(char* out, size_t size) {
    return finish(
        snprintf(out, size, "IDENT:brand=%s;fw=%s;proto=%d;feat=%s\n", WRF_BRAND, WRF_FW_VERSION, WRF_PROTO_VERSION,
                 WRF_FEATURES),
        size);
}

size_t fw_fmt_caps(char* out, size_t size) {
    return finish(snprintf(out, size, "CAPS:%s\n", WRF_FEATURES), size);
}

static void fmt_mac(const uint8_t m[6], char s[18]) {
    static const char hx[] = "0123456789ABCDEF";
    for(int i = 0; i < 6; i++) {
        s[i * 3] = hx[m[i] >> 4];
        s[i * 3 + 1] = hx[m[i] & 15];
        s[i * 3 + 2] = i < 5 ? ':' : '\0';
    }
}

size_t fw_fmt_ap(char* out, size_t size, uint16_t idx, const WifiApRecord* ap) {
    /* percent-encode everything outside printable ASCII plus '|' and '%' */
    char ssid[32 * 3 + 1];
    size_t o = 0;
    uint8_t n = ap->ssid_len > 32 ? 32 : ap->ssid_len;
    for(uint8_t i = 0; i < n; i++) {
        uint8_t b = ap->ssid[i];
        if(b < 0x20 || b > 0x7e || b == '|' || b == '%') {
            static const char hx[] = "0123456789ABCDEF";
            ssid[o++] = '%';
            ssid[o++] = hx[b >> 4];
            ssid[o++] = hx[b & 15];
        } else {
            ssid[o++] = (char)b;
        }
    }
    ssid[o] = '\0';
    char mac[18];
    fmt_mac(ap->bssid, mac);
    return finish(
        snprintf(out, size, "AP2:%u|%s|%s|%u|%lu|%d|%d\n", idx, ssid, mac, ap->channel, (unsigned long)ap->security,
                 ap->rssi, ap->pmf),
        size);
}

size_t fw_fmt_rssi(char* out, size_t size, const uint8_t bssid[6], uint16_t ch, bool valid, int16_t rssi, uint32_t ms) {
    char mac[18];
    fmt_mac(bssid, mac);
    if(!valid) return finish(snprintf(out, size, "RSSI:%s|%u|-|%lu\n", mac, ch, (unsigned long)ms), size);
    return finish(snprintf(out, size, "RSSI:%s|%u|%d|%lu\n", mac, ch, rssi, (unsigned long)ms), size);
}

size_t fw_fmt_sta_status(char* out, size_t size, const StaTrack* t, uint16_t ch, uint32_t elapsed_ms) {
    char mac[18];
    fmt_mac(t->bssid, mac);
    return finish(snprintf(out, size, "STAS:%s|%u|%u|%lu|%lu|%lu|%lu\n", mac, ch, t->count, (unsigned long)t->frames_all,
                           (unsigned long)t->frames_bss, (unsigned long)t->full_drops, (unsigned long)elapsed_ms),
                  size);
}

size_t fw_fmt_sta(char* out, size_t size, const StaEntry* e, uint32_t now) {
    char mac[18], fl[7], rssi[8], rage[12];
    fmt_mac(e->mac, mac);
    sta_ev_string(e->flags, fl);
    if(e->rssi_valid) {
        snprintf(rssi, sizeof(rssi), "%d", e->rssi);
        snprintf(rage, sizeof(rage), "%lu", (unsigned long)(now - e->rssi_ms));
    } else {
        snprintf(rssi, sizeof(rssi), "-");
        snprintf(rage, sizeof(rage), "-");
    }
    return finish(snprintf(out, size, "STA2:%s|%s|%c|%s|%s|%lu|%lu|%lu\n", mac, fl, sta_ev_letter(e->last), rssi, rage,
                           (unsigned long)e->frames, (unsigned long)(now - e->first_ms),
                           (unsigned long)(now - e->last_ms)),
                  size);
}

size_t fw_fmt_err(char* out, size_t size, const char* verb, const char* code) {
    return finish(snprintf(out, size, "ERR:%s:%s\n", verb, code), size);
}
