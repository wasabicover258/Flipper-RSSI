/*
 * WRF firmware – beacon / probe response parser. See beacon_parse.h.
 * Field layout per IEEE 802.11 (management frame header 24 bytes, fixed fields 12 bytes).
 * SPDX-License-Identifier: MIT
 */
#include "beacon_parse.h"

#include <string.h>

#define HDR_LEN   24u
#define FIXED_LEN 12u /* timestamp 8, beacon interval 2, capability 2 */
#define CAP_PRIVACY 0x0010u

#define IE_SSID   0
#define IE_DS     3
#define IE_RSN    48
#define IE_HT_OP  61
#define IE_VENDOR 221

bool wrf_frame_ta(const uint8_t* f, size_t len, uint8_t ta[6]) {
    if(!f || len < 16) return false;
    memcpy(ta, f + 10, 6);
    return true;
}

static uint16_t le16(const uint8_t* p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}

/* Parse an RSN element body. Returns false if malformed. */
static bool parse_rsn(const uint8_t* p, size_t n, uint32_t* sec, int8_t* pmf) {
    if(n < 2 || le16(p) != 1) return false; /* version 1 */
    size_t o = 2;
    uint32_t s = 0;
    bool psk = false, sae = false, other_akm = false;
    /* group cipher */
    if(o + 4 > n) {
        *sec |= WRF_SEC_WPA2 | WRF_SEC_AES; /* defaults per standard */
        *pmf = 0;
        return true;
    }
    o += 4;
    /* pairwise ciphers */
    if(o + 2 > n) return false;
    uint16_t pc = le16(p + o);
    o += 2;
    if(pc > 16 || o + 4u * pc > n) return false;
    for(uint16_t i = 0; i < pc; i++) {
        const uint8_t* c = p + o + 4u * i;
        if(c[0] == 0x00 && c[1] == 0x0F && c[2] == 0xAC) {
            if(c[3] == 2) s |= WRF_SEC_TKIP;
            if(c[3] == 4 || c[3] == 8 || c[3] == 9 || c[3] == 10) s |= WRF_SEC_AES;
        }
    }
    o += 4u * pc;
    /* AKM suites */
    if(o + 2 > n) {
        *sec |= WRF_SEC_WPA2 | s;
        *pmf = 0;
        return true;
    }
    uint16_t ac = le16(p + o);
    o += 2;
    if(ac > 16 || o + 4u * ac > n) return false;
    for(uint16_t i = 0; i < ac; i++) {
        const uint8_t* a = p + o + 4u * i;
        if(a[0] == 0x00 && a[1] == 0x0F && a[2] == 0xAC) {
            switch(a[3]) {
            case 2: /* PSK */
            case 6: /* PSK-SHA256 */
                psk = true;
                break;
            case 8: /* SAE */
            case 9: /* FT-SAE */
            case 24: /* SAE-EXT-KEY */
                sae = true;
                break;
            default:
                other_akm = true; /* 802.1X etc. */
                break;
            }
        } else {
            other_akm = true;
        }
    }
    o += 4u * ac;
    if(sae) s |= WRF_SEC_WPA3;
    if(psk || other_akm || !sae) s |= WRF_SEC_WPA2;
    if(sae && !psk && !other_akm) s &= ~WRF_SEC_WPA2;
    /* RSN capabilities: bit 6 MFPR, bit 7 MFPC */
    int8_t m = 0;
    if(o + 2 <= n) {
        uint16_t cap = le16(p + o);
        if(cap & 0x0040) m = 2;
        else if(cap & 0x0080) m = 1;
    }
    if(sae && !psk && !other_akm && m < 2) m = 2; /* WPA3-SAE mandates PMF */
    *sec |= s;
    *pmf = m;
    return true;
}

static bool is_wpa1_ie(const uint8_t* p, size_t n) {
    return n >= 4 && p[0] == 0x00 && p[1] == 0x50 && p[2] == 0xF2 && p[3] == 0x01;
}

bool wrf_parse_beacon(const uint8_t* f, size_t len, uint16_t channel_hint, int16_t rssi, WifiApRecord* out) {
    if(!f || !out || len < HDR_LEN + FIXED_LEN) return false;
    uint16_t fc = le16(f);
    uint8_t type = (fc >> 2) & 0x3;
    uint8_t subtype = (fc >> 4) & 0xF;
    if(type != 0 || (subtype != 8 && subtype != 5)) return false;

    memset(out, 0, sizeof(*out));
    memcpy(out->bssid, f + 16, 6); /* addr3 = BSSID */
    out->channel = channel_hint;
    out->rssi = rssi;
    out->pmf = 0;

    uint16_t cap = le16(f + HDR_LEN + 10);
    bool have_rsn = false, have_wpa = false, have_ssid = false;
    uint32_t sec = 0;
    int8_t pmf = 0;

    size_t o = HDR_LEN + FIXED_LEN;
    while(o + 2 <= len) {
        uint8_t id = f[o];
        uint8_t n = f[o + 1];
        /* Truncated element: stop here and keep what was parsed. The driver may append
         * an FCS (4 bytes) after the last IE, which must not invalidate the frame. */
        if(o + 2u + n > len) break;
        const uint8_t* b = f + o + 2;
        switch(id) {
        case IE_SSID:
            if(!have_ssid) {
                if(n > 32) return false;
                memcpy(out->ssid, b, n);
                out->ssid_len = n;
                /* all-zero SSID = hidden network */
                bool zero = true;
                for(uint8_t i = 0; i < n; i++)
                    if(b[i]) zero = false;
                if(zero) out->ssid_len = 0;
                have_ssid = true;
            }
            break;
        case IE_DS:
            if(n >= 1 && b[0] >= 1 && b[0] <= 14) out->channel = b[0];
            break;
        case IE_HT_OP:
            if(n >= 1 && b[0] >= 1) out->channel = b[0];
            break;
        case IE_RSN:
            if(!have_rsn && parse_rsn(b, n, &sec, &pmf)) have_rsn = true;
            break;
        case IE_VENDOR:
            if(is_wpa1_ie(b, n)) have_wpa = true;
            break;
        default:
            break;
        }
        o += 2u + n;
    }
    if(!have_ssid) return false;

    if(have_wpa) sec |= WRF_SEC_WPA | (have_rsn ? 0 : WRF_SEC_TKIP);
    if(!have_rsn && !have_wpa && (cap & CAP_PRIVACY)) sec |= WRF_SEC_WEP;
    out->security = sec;
    out->pmf = have_rsn ? pmf : 0;
    return true;
}
