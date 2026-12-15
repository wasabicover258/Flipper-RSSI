/*
 * Host tests for the WRF firmware core, plus an integration test that connects the
 * FAP session state machine (src/fap/session.c) to the firmware state machine
 * through an in-memory "UART".
 * SPDX-License-Identifier: MIT
 */
#include "../app_main.h"
#include "../beacon_parse.h"
#include "../sta_track.h"
#include "../uart_protocol.h"
#include "wifi_scan_mock.h"

#include "../../fap/protocol.h"
#include "../../fap/session.h"
#include "../../fap/sta_table.h"

#include <stdio.h>
#include <string.h>

static int g_fail = 0, g_pass = 0;
#define CHECK(c)                                                \
    do {                                                        \
        if(c) {                                                 \
            g_pass++;                                           \
        } else {                                                \
            g_fail++;                                           \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
        }                                                       \
    } while(0)
#define CHECK_STR(a, b) CHECK(strcmp((a), (b)) == 0)

/* ---------- captured firmware output ---------- */
static char g_out[128][FW_OUT_LINE_MAX];
static int g_out_n;
static void capture(const char* line, void* ctx) {
    (void)ctx;
    if(g_out_n < 128) snprintf(g_out[g_out_n++], FW_OUT_LINE_MAX, "%s", line);
}
static void feed(FwApp* a, const char* s, uint32_t now) {
    while(*s) fw_app_rx_byte(a, (uint8_t)*s++, now);
}

static void test_line_buf(void) {
    FwLineBuf lb;
    fw_line_init(&lb);
    const char* s = "HELLO\r\n";
    bool got = false;
    while(*s) got = fw_line_feed(&lb, (uint8_t)*s++) || got;
    CHECK(got);
    CHECK_STR(lb.buf, "HELLO");

    /* overlong line is dropped whole, next line still works */
    for(int i = 0; i < 200; i++) CHECK(!fw_line_feed(&lb, 'A'));
    CHECK(!fw_line_feed(&lb, '\n'));
    CHECK(lb.dropped == 1);
    s = "PING\n";
    got = false;
    while(*s) got = fw_line_feed(&lb, (uint8_t)*s++) || got;
    CHECK(got && strcmp(lb.buf, "PING") == 0);

    /* binary garbage */
    CHECK(!fw_line_feed(&lb, 0x01));
    CHECK(!fw_line_feed(&lb, '\n'));
    CHECK(lb.dropped == 2);
}

static void test_commands(void) {
    FwCommand c;
    CHECK(fw_parse_command("HELLO").type == FwCmdHello);
    CHECK(fw_parse_command("HELLO x").type == FwCmdBadArgs);
    CHECK(fw_parse_command("").type == FwCmdNone);
    CHECK(fw_parse_command("   ").type == FwCmdNone);
    c = fw_parse_command("LISTAP");
    CHECK(c.type == FwCmdListAp && c.rounds == 1);
    c = fw_parse_command("LISTAP 3");
    CHECK(c.type == FwCmdListAp && c.rounds == 3);
    CHECK(fw_parse_command("LISTAP 4").type == FwCmdBadArgs);
    CHECK(fw_parse_command("LISTAP 0").type == FwCmdBadArgs);
    c = fw_parse_command("RSSI_START AA:BB:CC:DD:EE:01 149");
    CHECK(c.type == FwCmdRssiStart && c.channel == 149 && c.bssid[5] == 1);
    CHECK(fw_parse_command("RSSI_START AA:BB:CC:DD:EE 149").type == FwCmdBadArgs);
    CHECK(fw_parse_command("RSSI_START AA:BB:CC:DD:EE:01 0").type == FwCmdBadArgs);
    CHECK(fw_parse_command("RSSI_START AA:BB:CC:DD:EE:01").type == FwCmdBadArgs);
    CHECK(fw_parse_command("DEAUTH AA:BB:CC:DD:EE:01 1").type == FwCmdUnknown); /* not implemented, ever */
    CHECK(fw_parse_command("a b c d e").type == FwCmdBadArgs);
}

static void test_format(void) {
    char b[FW_OUT_LINE_MAX];
    CHECK(fw_fmt_ident(b, sizeof(b)) > 0);
    CHECK(strncmp(b, "IDENT:brand=WRF;", 16) == 0);
    WifiApRecord r;
    memset(&r, 0, sizeof(r));
    memcpy(r.ssid, "a|b%\xC3\xA9", 6);
    r.ssid_len = 6;
    r.bssid[5] = 0x10;
    r.channel = 36;
    r.rssi = -55;
    r.pmf = 1;
    r.security = 4194308;
    CHECK(fw_fmt_ap(b, sizeof(b), 7, &r) > 0);
    CHECK_STR(b, "AP2:7|a%7Cb%25%C3%A9|00:00:00:00:00:10|36|4194308|-55|1\n");
    /* worst case: 32 bytes all encoded still fits */
    memset(r.ssid, 0xFF, 32);
    r.ssid_len = 32;
    CHECK(fw_fmt_ap(b, sizeof(b), 63, &r) > 0);
    CHECK(fw_fmt_ap(b, 20, 63, &r) == 0); /* overflow reported, not truncated silently */
    uint8_t m[6] = {1, 2, 3, 4, 5, 6};
    CHECK(fw_fmt_rssi(b, sizeof(b), m, 6, false, 0, 99) > 0);
    CHECK_STR(b, "RSSI:01:02:03:04:05:06|6|-|99\n");
}

static void test_state_machine(void) {
    FwApp a;
    mock_radio_reset();
    g_out_n = 0;
    fw_app_init(&a, capture, NULL);

    feed(&a, "HELLO\n", 0);
    CHECK(g_out_n == 1 && strncmp(g_out[0], "IDENT:", 6) == 0);
    feed(&a, "FOO\n", 0);
    CHECK_STR(g_out[1], "ERR:UNKNOWN\n");

    /* scan */
    mock_radio_add("Home", 1, 36, -50, 4194308, 1);
    mock_radio_add("", 2, 6, -70, 0, 0);
    g_mock.polls_until_done = 3;
    g_out_n = 0;
    feed(&a, "LISTAP\n", 100);
    CHECK(a.state == FwStateScanning);
    feed(&a, "LISTAP\n", 101);
    CHECK_STR(g_out[0], "ERR:LISTAP:busy\n");
    fw_app_poll(&a, 200);
    fw_app_poll(&a, 300);
    fw_app_poll(&a, 400);
    CHECK(a.state == FwStateIdle);
    CHECK(g_out_n == 4);
    CHECK(strncmp(g_out[1], "AP2:0|Home|", 11) == 0);
    CHECK(strncmp(g_out[2], "AP2:1||", 7) == 0);
    CHECK_STR(g_out[3], "SCAN:OK\n");

    /* scan timeout */
    g_out_n = 0;
    g_mock.hang = true;
    feed(&a, "LISTAP\n", 1000);
    fw_app_poll(&a, 1000 + FW_SCAN_TIMEOUT_MS);
    CHECK(a.state == FwStateIdle && g_mock.aborts == 1);
    CHECK_STR(g_out[0], "SCAN:ERR timeout\n");
    g_mock.hang = false;

    /* STOP aborts a running scan */
    g_out_n = 0;
    g_mock.polls_until_done = 100;
    feed(&a, "LISTAP\n", 2000);
    feed(&a, "STOP\n", 2001);
    CHECK(a.state == FwStateIdle && g_mock.aborts == 2);

    /* tracking stream */
    g_out_n = 0;
    g_mock.next_rssi = -44;
    feed(&a, "RSSI_START AA:BB:CC:DD:EE:01 36\n", 3000);
    CHECK(a.state == FwStateTracking && g_mock.tracking);
    fw_app_poll(&a, 3200); /* before period: nothing */
    CHECK(g_out_n == 0);
    fw_app_poll(&a, 3500);
    CHECK_STR(g_out[0], "RSSI:AA:BB:CC:DD:EE:01|36|-44|3500\n");
    g_mock.next_rssi_missing = true;
    fw_app_poll(&a, 4000);
    CHECK_STR(g_out[1], "RSSI:AA:BB:CC:DD:EE:01|36|-|4000\n");
    feed(&a, "RSSI_STOP\n", 4100);
    CHECK(a.state == FwStateIdle && !g_mock.tracking);
    CHECK_STR(g_out[2], "RSSI:END\n");

    /* tracking ends itself without any command */
    g_out_n = 0;
    feed(&a, "RSSI_START AA:BB:CC:DD:EE:01 36\n", 10000);
    fw_app_poll(&a, 10000 + FW_RSSI_MAX_IDLE_MS);
    CHECK(a.state == FwStateIdle);
    CHECK_STR(g_out[g_out_n - 1], "RSSI:END\n");
}


/* ---------- beacon parser (synthetic frames per IEEE 802.11 layout) ---------- */

typedef struct {
    uint8_t b[300];
    size_t n;
} Frame;

static void fr_init(Frame* f, uint8_t fc0, uint16_t cap) {
    static const uint8_t bssid[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
    memset(f, 0, sizeof(*f));
    f->b[0] = fc0; /* 0x80 beacon, 0x50 probe response, 0x08 data */
    memset(f->b + 4, 0xFF, 6); /* addr1 */
    memcpy(f->b + 10, bssid, 6); /* addr2 */
    memcpy(f->b + 16, bssid, 6); /* addr3 */
    f->n = 24 + 8 + 2;
    f->b[f->n++] = (uint8_t)(cap & 0xFF);
    f->b[f->n++] = (uint8_t)(cap >> 8);
}
static void fr_ie(Frame* f, uint8_t id, const uint8_t* d, uint8_t len) {
    f->b[f->n++] = id;
    f->b[f->n++] = len;
    memcpy(f->b + f->n, d, len);
    f->n += len;
}
static void fr_ssid(Frame* f, const char* s) {
    fr_ie(f, 0, (const uint8_t*)s, (uint8_t)strlen(s));
}
/* RSN with one CCMP pairwise, given AKM list and capabilities */
static void fr_rsn(Frame* f, const uint8_t* akms, uint8_t n_akm, uint16_t caps) {
    uint8_t d[64];
    size_t o = 0;
    d[o++] = 1; d[o++] = 0; /* version */
    d[o++] = 0x00; d[o++] = 0x0F; d[o++] = 0xAC; d[o++] = 4; /* group CCMP */
    d[o++] = 1; d[o++] = 0; /* pairwise count */
    d[o++] = 0x00; d[o++] = 0x0F; d[o++] = 0xAC; d[o++] = 4;
    d[o++] = n_akm; d[o++] = 0;
    for(uint8_t i = 0; i < n_akm; i++) {
        d[o++] = 0x00; d[o++] = 0x0F; d[o++] = 0xAC; d[o++] = akms[i];
    }
    d[o++] = (uint8_t)(caps & 0xFF);
    d[o++] = (uint8_t)(caps >> 8);
    fr_ie(f, 48, d, (uint8_t)o);
}

static void test_beacon(void) {
    Frame f;
    WifiApRecord r;
    uint8_t ch6 = 6;
    const uint8_t akm_psk[] = {2}, akm_sae[] = {8}, akm_trans[] = {2, 8};

    /* WPA2-PSK, PMF capable, DS channel overrides adjacent-channel hint, FCS appended */
    fr_init(&f, 0x80, 0x0411);
    fr_ssid(&f, "HomeNet");
    fr_ie(&f, 3, &ch6, 1);
    fr_rsn(&f, akm_psk, 1, 0x0080);
    memcpy(f.b + f.n, "\xDE\xAD\xBE\xEF", 4); /* FCS */
    f.n += 4;
    CHECK(wrf_parse_beacon(f.b, f.n, 5, -47, &r));
    CHECK(r.ssid_len == 7 && memcmp(r.ssid, "HomeNet", 7) == 0);
    CHECK(r.channel == 6);
    CHECK(r.rssi == -47);
    CHECK(r.security == (WRF_SEC_WPA2 | WRF_SEC_AES));
    CHECK(r.pmf == 1);
    CHECK(r.bssid[0] == 0x02 && r.bssid[5] == 0x55);

    /* WPA3-SAE only: PMF forced to required */
    fr_init(&f, 0x80, 0x0011);
    fr_ssid(&f, "W3");
    fr_rsn(&f, akm_sae, 1, 0x0000);
    CHECK(wrf_parse_beacon(f.b, f.n, 36, -60, &r));
    CHECK(r.security == (WRF_SEC_WPA3 | WRF_SEC_AES));
    CHECK(r.pmf == 2);

    /* WPA2/WPA3 transition, MFPC */
    fr_init(&f, 0x50, 0x0011); /* probe response */
    fr_ssid(&f, "Mix");
    fr_rsn(&f, akm_trans, 2, 0x0080);
    CHECK(wrf_parse_beacon(f.b, f.n, 149, -70, &r));
    CHECK(r.security == (WRF_SEC_WPA2 | WRF_SEC_WPA3 | WRF_SEC_AES));
    CHECK(r.pmf == 1);

    /* MFPR set */
    fr_init(&f, 0x80, 0x0011);
    fr_ssid(&f, "Req");
    fr_rsn(&f, akm_psk, 1, 0x00C0);
    CHECK(wrf_parse_beacon(f.b, f.n, 1, -70, &r) && r.pmf == 2);

    /* open */
    fr_init(&f, 0x80, 0x0001);
    fr_ssid(&f, "Cafe");
    CHECK(wrf_parse_beacon(f.b, f.n, 1, -70, &r) && r.security == 0 && r.pmf == 0);

    /* WEP: privacy bit without RSN/WPA */
    fr_init(&f, 0x80, 0x0011);
    fr_ssid(&f, "Old");
    CHECK(wrf_parse_beacon(f.b, f.n, 1, -70, &r) && r.security == WRF_SEC_WEP);

    /* WPA1 vendor IE only */
    const uint8_t wpa1[] = {0x00, 0x50, 0xF2, 0x01, 0x01, 0x00};
    fr_init(&f, 0x80, 0x0011);
    fr_ssid(&f, "Wpa1");
    fr_ie(&f, 221, wpa1, sizeof(wpa1));
    CHECK(wrf_parse_beacon(f.b, f.n, 1, -70, &r) && r.security == (WRF_SEC_WPA | WRF_SEC_TKIP));

    /* hidden: empty and all-zero SSID */
    fr_init(&f, 0x80, 0x0001);
    fr_ssid(&f, "");
    CHECK(wrf_parse_beacon(f.b, f.n, 1, -70, &r) && r.ssid_len == 0);
    const uint8_t zeros[5] = {0};
    fr_init(&f, 0x80, 0x0001);
    fr_ie(&f, 0, zeros, 5);
    CHECK(wrf_parse_beacon(f.b, f.n, 1, -70, &r) && r.ssid_len == 0);

    /* 5 GHz: HT operation primary channel */
    uint8_t htop[22] = {40};
    fr_init(&f, 0x80, 0x0001);
    fr_ssid(&f, "Five");
    fr_ie(&f, 61, htop, sizeof(htop));
    CHECK(wrf_parse_beacon(f.b, f.n, 36, -70, &r) && r.channel == 40);

    /* rejected frames */
    fr_init(&f, 0x08, 0x0001); /* data frame */
    fr_ssid(&f, "x");
    CHECK(!wrf_parse_beacon(f.b, f.n, 1, -70, &r));
    fr_init(&f, 0x80, 0x0001); /* no SSID element */
    CHECK(!wrf_parse_beacon(f.b, f.n, 1, -70, &r));
    fr_init(&f, 0x80, 0x0001); /* SSID > 32 */
    fr_ssid(&f, "123456789012345678901234567890123");
    CHECK(!wrf_parse_beacon(f.b, f.n, 1, -70, &r));
    CHECK(!wrf_parse_beacon(f.b, 30, 1, -70, &r)); /* too short */
    CHECK(!wrf_parse_beacon(NULL, 100, 1, -70, &r));

    /* malformed RSN (pairwise count beyond element) is ignored, frame kept */
    const uint8_t bad_rsn[] = {1, 0, 0x00, 0x0F, 0xAC, 4, 0xFF, 0x00};
    fr_init(&f, 0x80, 0x0011);
    fr_ssid(&f, "Bad");
    fr_ie(&f, 48, bad_rsn, sizeof(bad_rsn));
    CHECK(wrf_parse_beacon(f.b, f.n, 1, -70, &r) && r.security == WRF_SEC_WEP);

    /* truncated last element: earlier fields survive */
    fr_init(&f, 0x80, 0x0001);
    fr_ssid(&f, "Trunc");
    f.b[f.n++] = 48;
    f.b[f.n++] = 200; /* claims 200 bytes, none follow */
    CHECK(wrf_parse_beacon(f.b, f.n, 1, -70, &r) && r.ssid_len == 5);

    /* transmitter address */
    uint8_t ta[6];
    CHECK(wrf_frame_ta(f.b, f.n, ta) && ta[5] == 0x55);
    CHECK(!wrf_frame_ta(f.b, 10, ta));

    /* end to end: firmware record -> AP2 line -> FAP parser */
    fr_init(&f, 0x80, 0x0011);
    fr_ie(&f, 0, (const uint8_t*)"Caf\xC3\xA9|1", 7);
    fr_rsn(&f, akm_sae, 1, 0x00C0);
    CHECK(wrf_parse_beacon(f.b, f.n, 44, -66, &r));
    char line[FW_OUT_LINE_MAX];
    CHECK(fw_fmt_ap(line, sizeof(line), 3, &r) > 0);
    line[strlen(line) - 1] = '\0';
    WrfLine l;
    CHECK(wrf_parse_line(line, &l) == WrfLineAp);
    CHECK(strcmp(l.u.ap.ssid, "Caf??|1") == 0);
    CHECK(l.u.ap.channel == 44 && l.u.ap.rssi == -66 && l.u.ap.pmf == 2);
    CHECK(strcmp(wrf_security_label(l.u.ap.security), "WPA3") == 0);
}

/* ---------- passive station observation ---------- */

static const uint8_t B_[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x03};
static const uint8_t S1[6] = {0x02, 0x53, 0x49, 0x4D, 0x00, 0x01};
static const uint8_t S2[6] = {0x3C, 0x22, 0xFB, 0x00, 0x00, 0x02};
static const uint8_t OTHER[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x99};
static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static const uint8_t MCAST[6] = {0x01, 0x00, 0x5E, 0x00, 0x00, 0xFB};

static StaFrameResult hdr(StaTrack* t, uint8_t fc0, uint8_t fc1, const uint8_t* a1, const uint8_t* a2,
                          const uint8_t* a3, int8_t rssi, uint32_t now) {
    uint8_t h[40];
    memset(h, 0xEE, sizeof(h)); /* body bytes must never matter */
    mock_build_hdr(h, fc0, fc1, a1, a2, a3);
    return sta_track_frame(t, h, sizeof(h), rssi, now);
}

static void test_sta_track(void) {
    static StaTrack t;
    sta_track_init(&t, B_);
    /* data station -> AP (ToDS): D, RSSI is the station's */
    CHECK(hdr(&t, 0x08, 0x01, B_, S1, OTHER, -58, 1000) == StaFrameStation);
    CHECK(t.count == 1 && memcmp(t.e[0].mac, S1, 6) == 0);
    CHECK(t.e[0].flags == STA_EV_DATA_TX && t.e[0].rssi_valid && t.e[0].rssi == -58 && t.e[0].rssi_ms == 1000);
    /* QoS null data from the same station (power save) also counts as D */
    CHECK(hdr(&t, 0xC8, 0x11, B_, S1, B_, -60, 1100) == StaFrameStation);
    CHECK(t.e[0].frames == 2 && t.e[0].rssi == -60);
    /* data AP -> station (FromDS): R, RSSI is the AP's -> not stored for the station */
    CHECK(hdr(&t, 0x88, 0x02, S2, B_, OTHER, -40, 1200) == StaFrameStation);
    CHECK(t.count == 2 && t.e[1].flags == STA_EV_DATA_RX && !t.e[1].rssi_valid);
    /* group traffic from the AP: BSS frame but no station */
    CHECK(hdr(&t, 0x08, 0x02, BCAST, B_, OTHER, -40, 1300) == StaFrameBssOnly);
    CHECK(hdr(&t, 0x08, 0x02, MCAST, B_, OTHER, -40, 1300) == StaFrameBssOnly);
    /* other BSSID ignored, both directions */
    CHECK(hdr(&t, 0x08, 0x01, OTHER, S1, OTHER, -50, 1400) == StaFrameIgnored);
    CHECK(hdr(&t, 0x08, 0x02, S1, OTHER, OTHER, -50, 1400) == StaFrameIgnored);
    /* WDS and ad-hoc data: no station/AP relation */
    CHECK(hdr(&t, 0x08, 0x03, B_, S1, B_, -50, 1500) == StaFrameBssOnly);
    CHECK(hdr(&t, 0x08, 0x00, S1, S2, B_, -50, 1500) == StaFrameBssOnly);
    /* control frames (ACK/RTS) ignored */
    CHECK(hdr(&t, 0xB4, 0x00, B_, S1, B_, -50, 1500) == StaFrameIgnored);
    /* beacon: AP only */
    CHECK(hdr(&t, 0x80, 0x00, BCAST, B_, B_, -40, 1600) == StaFrameBssOnly);
    CHECK(t.count == 2);
    /* management: assoc request station -> AP, then assoc response AP -> station */
    uint8_t s3[6] = {0x02, 0x53, 0x49, 0x4D, 0x00, 0x03};
    CHECK(hdr(&t, 0x00, 0x00, B_, s3, B_, -70, 1700) == StaFrameStation);
    CHECK(t.e[2].flags == STA_EV_ASSOC && t.e[2].rssi_valid && t.e[2].rssi == -70);
    CHECK(hdr(&t, 0x10, 0x00, s3, B_, B_, -40, 1800) == StaFrameStation);
    CHECK(t.e[2].rssi == -70); /* AP's frame does not overwrite */
    /* auth */
    uint8_t s4[6] = {0x02, 0x53, 0x49, 0x4D, 0x00, 0x04};
    CHECK(hdr(&t, 0xB0, 0x00, B_, s4, B_, -66, 1900) == StaFrameStation);
    CHECK(t.e[3].flags == STA_EV_AUTH);
    /* probe request with wildcard BSSID is not tied to this AP */
    uint8_t s5[6] = {0x02, 0x53, 0x49, 0x4D, 0x00, 0x05};
    CHECK(hdr(&t, 0x40, 0x00, BCAST, s5, BCAST, -80, 2000) == StaFrameIgnored);
    /* probe response from the AP to a station: P */
    CHECK(hdr(&t, 0x50, 0x00, s5, B_, B_, -40, 2100) == StaFrameStation);
    CHECK(t.e[4].flags == STA_EV_PROBE && !t.e[4].rssi_valid);
    /* deauth AP -> station after data: last = L */
    CHECK(hdr(&t, 0xC0, 0x00, S1, B_, B_, -40, 2200) == StaFrameStation);
    CHECK(t.e[0].last == STA_EV_LEAVE && (t.e[0].flags & STA_EV_DATA_TX));
    /* frames that are too short or have a wrong protocol version */
    uint8_t h[24];
    mock_build_hdr(h, 0x08, 0x01, B_, S1, B_);
    CHECK(sta_track_frame(&t, h, 23, -50, 2300) == StaFrameIgnored);
    CHECK(sta_track_frame(&t, NULL, 24, -50, 2300) == StaFrameIgnored);
    h[0] = 0x09;
    CHECK(sta_track_frame(&t, h, 24, -50, 2300) == StaFrameIgnored);
    /* the AP itself is never a station */
    CHECK(hdr(&t, 0x08, 0x01, B_, B_, B_, -50, 2400) == StaFrameBssOnly);
    CHECK(t.count == 5);
    CHECK(t.frames_all > t.frames_bss && t.frames_bss > 0);

    /* letters */
    char s[7];
    sta_ev_string(STA_EV_DATA_TX | STA_EV_PROBE | STA_EV_LEAVE, s);
    CHECK_STR(s, "DPL");
    sta_ev_string(0, s);
    CHECK_STR(s, "-");
    CHECK(sta_ev_letter(STA_EV_DATA_RX) == 'R' && sta_ev_letter(0) == '-');

    /* expiry */
    CHECK(sta_track_expire(&t, 1200 + STA_TRACK_MAX_AGE_MS - 1) == 0);
    CHECK(sta_track_expire(&t, 1800 + STA_TRACK_MAX_AGE_MS) == 2); /* S2 (last 1200) and s3 (last 1800) */
    CHECK(t.count == 3 && memcmp(t.e[0].mac, S1, 6) == 0);

    /* full table: drops while all are fresh, evicts the oldest once it is old enough */
    sta_track_init(&t, B_);
    uint8_t m[6] = {0x02, 0, 0, 0, 0, 0};
    for(int i = 0; i < (int)STA_TRACK_MAX; i++) {
        m[5] = (uint8_t)i;
        CHECK(hdr(&t, 0x08, 0x01, B_, m, B_, -50, 10000 + (uint32_t)i) == StaFrameStation);
    }
    m[5] = 200;
    CHECK(hdr(&t, 0x08, 0x01, B_, m, B_, -50, 20000) == StaFrameDropped);
    CHECK(t.full_drops == 1 && t.count == STA_TRACK_MAX);
    CHECK(hdr(&t, 0x08, 0x01, B_, m, B_, -50, 10000 + STA_TRACK_EVICT_MS) == StaFrameStation);
    CHECK(t.count == STA_TRACK_MAX && t.e[0].mac[5] == 200 && t.e[0].frames == 1);

    /* output line round trip into the FAP parser */
    sta_track_init(&t, B_);
    hdr(&t, 0x08, 0x01, B_, S1, B_, -61, 5000);
    hdr(&t, 0x88, 0x02, S2, B_, B_, -40, 5200);
    char line[FW_OUT_LINE_MAX];
    CHECK(fw_fmt_sta(line, sizeof(line), &t.e[0], 6000) > 0);
    CHECK_STR(line, "STA2:02:53:49:4D:00:01|D|D|-61|1000|1|1000|1000\n");
    CHECK(fw_fmt_sta(line, sizeof(line), &t.e[1], 6000) > 0);
    CHECK_STR(line, "STA2:3C:22:FB:00:00:02|R|R|-|-|1|800|800\n");
    line[strlen(line) - 1] = '\0';
    WrfLine l;
    CHECK(wrf_parse_line(line, &l) == WrfLineSta && l.u.sta.rssi == WRF_RSSI_INVALID);
    CHECK(fw_fmt_sta_status(line, sizeof(line), &t, 149, 3000) > 0);
    CHECK_STR(line, "STAS:AA:BB:CC:DD:EE:03|149|2|2|2|0|3000\n");
    line[strlen(line) - 1] = '\0';
    CHECK(wrf_parse_line(line, &l) == WrfLineStaStatus && l.u.sta_status.stations == 2);
    CHECK(fw_fmt_sta(line, 20, &t.e[0], 6000) == 0);
}

static void test_sta_commands(void) {
    FwCommand c = fw_parse_command("STA_START AA:BB:CC:DD:EE:03 149");
    CHECK(c.type == FwCmdStaStart && c.channel == 149 && c.bssid[5] == 3);
    CHECK(fw_parse_command("STA_START FF:FF:FF:FF:FF:FF 6").type == FwCmdBadArgs); /* group address */
    CHECK(fw_parse_command("STA_START AA:BB:CC:DD:EE:03").type == FwCmdBadArgs);
    CHECK(fw_parse_command("STA_START AA:BB:CC:DD:EE:03 197").type == FwCmdBadArgs);
    CHECK(fw_parse_command("STA_STOP").type == FwCmdStaStop);
    CHECK(fw_parse_command("STA_STOP x").type == FwCmdBadArgs);
    CHECK(fw_parse_command("STASCAN AABBCCDDEE03 149 8").type == FwCmdUnknown); /* original command: not ours */

    static FwApp a;
    mock_radio_reset();
    mock_radio_add("A", 3, 149, -50, 4194308, 1);
    g_mock.polls_until_done = 5;
    g_out_n = 0;
    fw_app_init(&a, capture, NULL);
    feed(&a, "HELLO\n", 0);
    CHECK(strstr(g_out[0], "feat=listap,rssi_track,sta_scan") != NULL);
    feed(&a, "CAPS\n", 0);
    CHECK_STR(g_out[1], "CAPS:listap,rssi_track,sta_scan\n");

    /* start, status every second, only changed stations are repeated */
    g_out_n = 0;
    feed(&a, "STA_START AA:BB:CC:DD:EE:03 149\n", 1000);
    CHECK(a.state == FwStateStations && g_mock.sta_on && g_mock.sta_channel == 149);
    fw_app_poll(&a, 1500);
    CHECK(g_out_n == 0);
    uint8_t h[24];
    mock_build_hdr(h, 0x08, 0x01, B_, S1, B_);
    mock_radio_frame(h, sizeof(h), -55, 1600);
    fw_app_poll(&a, 2000);
    CHECK(g_out_n == 2);
    CHECK(strncmp(g_out[0], "STAS:AA:BB:CC:DD:EE:03|149|1|", 29) == 0);
    CHECK(strncmp(g_out[1], "STA2:02:53:49:4D:00:01|D|D|-55|400|1|400|400", 44) == 0);
    fw_app_poll(&a, 3000); /* nothing new: status only */
    CHECK(g_out_n == 3 && strncmp(g_out[2], "STAS:", 5) == 0);

    /* LISTAP during the station scan: busy; STA_START again restarts cleanly */
    feed(&a, "LISTAP\n", 3100);
    CHECK_STR(g_out[3], "ERR:LISTAP:busy\n");
    feed(&a, "STA_START AA:BB:CC:DD:EE:04 6\n", 3200);
    CHECK_STR(g_out[4], "STAS:END\n");
    CHECK(a.state == FwStateStations && g_mock.sta_channel == 6 && g_mock.sta.count == 0);

    /* RSSI_START leaves the station mode */
    feed(&a, "RSSI_START AA:BB:CC:DD:EE:03 149\n", 3300);
    CHECK_STR(g_out[5], "STAS:END\n");
    CHECK(a.state == FwStateTracking && !g_mock.sta_on && g_mock.tracking);
    feed(&a, "RSSI_STOP\n", 3400);

    /* STA_STOP */
    g_out_n = 0;
    feed(&a, "STA_START AA:BB:CC:DD:EE:03 149\n", 4000);
    feed(&a, "STA_STOP\n", 4100);
    CHECK_STR(g_out[0], "STAS:END\n");
    CHECK(a.state == FwStateIdle && !g_mock.sta_on);
    feed(&a, "STA_STOP\n", 4200); /* idempotent, silent */
    CHECK(g_out_n == 1);

    /* radio refuses */
    g_mock.fail_sta = true;
    feed(&a, "STA_START AA:BB:CC:DD:EE:03 149\n", 5000);
    CHECK_STR(g_out[1], "ERR:STA_START:radio\n");
    CHECK(a.state == FwStateIdle);
    g_mock.fail_sta = false;

    /* busy while a sweep runs */
    feed(&a, "LISTAP\n", 6000);
    feed(&a, "STA_START AA:BB:CC:DD:EE:03 149\n", 6000);
    CHECK_STR(g_out[2], "ERR:STA_START:busy\n");
    for(uint32_t t = 6100; t < 7000; t += 100) fw_app_poll(&a, t);
    CHECK(a.state == FwStateIdle);

    /* idle timeout: no command for 60 s ends the observation */
    g_out_n = 0;
    feed(&a, "STA_START AA:BB:CC:DD:EE:03 149\n", 10000);
    fw_app_poll(&a, 10000 + FW_RSSI_MAX_IDLE_MS - 1);
    CHECK(a.state == FwStateStations);
    fw_app_poll(&a, 10000 + FW_RSSI_MAX_IDLE_MS);
    CHECK(a.state == FwStateIdle && !g_mock.sta_on);
    CHECK_STR(g_out[g_out_n - 1], "STAS:END\n");

    /* STOP ends it too */
    feed(&a, "STA_START AA:BB:CC:DD:EE:03 149\n", 80000);
    feed(&a, "STOP\n", 80100);
    CHECK(a.state == FwStateIdle && !g_mock.sta_on);
}

/* ---------- integration: FAP session <-> firmware over an in-memory link ---------- */

static FwApp g_fw;
static uint32_t g_now;
static Session g_s;
static int g_samples;
static int16_t g_last_raw;

static void fw_to_fap(const char* line, void* ctx) {
    (void)ctx;
    char buf[FW_OUT_LINE_MAX];
    snprintf(buf, sizeof(buf), "%s", line);
    size_t n = strlen(buf);
    if(n && buf[n - 1] == '\n') buf[n - 1] = '\0';
    session_on_line(&g_s, buf, g_now);
}
static void fap_to_fw(const char* cmd, void* ctx) {
    (void)ctx;
    feed(&g_fw, cmd, g_now);
}
static void sample(const uint8_t b[6], uint16_t ch, int16_t raw, uint32_t t, void* ctx) {
    (void)b;
    (void)ch;
    (void)t;
    (void)ctx;
    g_samples++;
    g_last_raw = raw;
}
static void run_ms(uint32_t ms) {
    for(uint32_t i = 0; i < ms; i += 100) {
        g_now += 100;
        fw_app_poll(&g_fw, g_now);
        session_tick(&g_s, g_now);
    }
}

static void test_integration(void) {
    mock_radio_reset();
    mock_radio_add("Mesh", 1, 36, -52, 4194308, 1);
    mock_radio_add("Mesh", 2, 6, -71, 4194308, 0);
    mock_radio_add("Pipe|Name", 3, 149, -60, 8388612, 2);
    g_mock.polls_until_done = 20; /* 2 s sweep */
    g_now = 0;
    fw_app_init(&g_fw, fw_to_fap, NULL);
    SessionConfig cfg;
    session_default_config(&cfg);
    session_init(&g_s, &cfg, fap_to_fw, sample, NULL);

    session_probe(&g_s, g_now);
    CHECK(g_s.have_ident && g_s.state == SessionIdle);
    CHECK(session_fast_mode_available(&g_s));

    session_start_scan(&g_s, g_now);
    run_ms(3000);
    CHECK(g_s.state == SessionApList);
    CHECK(g_s.table.count == 3); /* same SSID, two BSSIDs stay separate */
    int idx = ap_table_find(&g_s.table, (uint8_t[]){0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 3});
    CHECK(idx >= 0);
    CHECK_STR(g_s.table.e[idx].ap.ssid, "Pipe|Name");
    CHECK(g_s.table.e[idx].ap.pmf == 2);

    g_mock.next_rssi = -58;
    CHECK(session_track(&g_s, (uint16_t)idx, g_now));
    CHECK(g_s.mode == TrackModeFast && g_mock.tracking);
    int before = g_samples;
    run_ms(2000);
    CHECK(g_samples >= before + 3);
    CHECK(g_last_raw == -58);
    CHECK(g_s.filter.smoothed == -59 || g_s.filter.smoothed == -58 || g_s.filter.smoothed == -60);

    /* keep-alive prevents the firmware from ending the stream */
    run_ms(FW_RSSI_MAX_IDLE_MS + 5000);
    CHECK(g_fw.state == FwStateTracking);
    CHECK(g_s.mode == TrackModeFast);

    /* target disappears: misses, never 0 dBm */
    g_mock.next_rssi_missing = true;
    run_ms(1000);
    CHECK(g_last_raw == RSSI_NONE);
    CHECK(g_s.filter.smoothed == -58);

    session_stop(&g_s, g_now);
    CHECK(g_fw.state == FwStateIdle && !g_mock.tracking);
    CHECK(g_s.state == SessionApList);

    session_shutdown(&g_s);
    CHECK(g_fw.state == FwStateIdle);
}

/* FAP station view <-> firmware station observation, synthetic frames from the mock radio */
static void test_integration_stations(void) {
    mock_radio_reset();
    mock_radio_add("Home", 3, 36, -52, 4194308, 1);
    g_mock.polls_until_done = 10;
    g_now = 0;
    fw_app_init(&g_fw, fw_to_fap, NULL);
    SessionConfig cfg;
    session_default_config(&cfg);
    session_init(&g_s, &cfg, fap_to_fw, sample, NULL);
    session_probe(&g_s, g_now);
    CHECK(session_sta_available(&g_s));
    session_start_scan(&g_s, g_now);
    run_ms(2000);
    CHECK(g_s.state == SessionApList && g_s.table.count == 1);

    CHECK(session_sta_start(&g_s, 0, g_now) == StaStartOk);
    CHECK(g_fw.state == FwStateStations && g_mock.sta_channel == 36);
    run_ms(1500);
    CHECK(g_s.sta_run == StaRunActive && g_s.sta.count == 0); /* empty, but alive */

    const uint8_t* B = g_mock.aps[0].bssid;
    uint8_t h[24];
    for(int i = 0; i < 5; i++) {
        mock_build_hdr(h, 0x08, 0x01, B, S1, B);
        mock_radio_frame(h, sizeof(h), (int8_t)(-60 + i), g_now);
        mock_build_hdr(h, 0x88, 0x02, S2, B, B);
        mock_radio_frame(h, sizeof(h), -40, g_now);
        run_ms(200);
    }
    run_ms(1000);
    CHECK(g_s.sta.count == 2);
    int i1 = sta_table_find(&g_s.sta, S1), i2 = sta_table_find(&g_s.sta, S2);
    CHECK(i1 == 0 && i2 == 1); /* first-seen order */
    CHECK(sta_assess(&g_s.sta.e[i1]) == StaAssocLikely && g_s.sta.e[i1].rssi == -56);
    CHECK(sta_rssi_fresh(&g_s.sta.e[i1], g_now));
    CHECK(g_s.sta.e[i2].rssi == WRF_RSSI_INVALID); /* only received: no station RSSI */
    CHECK(g_s.sta.e[i1].frames == 5);
    CHECK(g_s.sta_status.stations == 2 && g_s.sta_status.channel == 36);

    /* keep-alive keeps it running past the firmware idle limit */
    run_ms(FW_RSSI_MAX_IDLE_MS + 5000);
    CHECK(g_fw.state == FwStateStations && g_s.sta_run == StaRunActive);
    CHECK(!sta_rssi_fresh(&g_s.sta.e[i1], g_now)); /* no new frames: RSSI is old now */

    /* board unplugged (no more lines): FAP notices */
    FwApp saved = g_fw;
    g_fw.emit = NULL;
    run_ms(cfg.sta_timeout_ms + 200);
    CHECK(g_s.sta_run == StaRunNoResponse);
    g_fw = saved;
    run_ms(1500);
    CHECK(g_s.sta_run == StaRunActive);

    session_sta_stop(&g_s, g_now);
    CHECK(g_fw.state == FwStateIdle && !g_mock.sta_on);
    CHECK(g_s.state == SessionApList && g_s.sta.count == 2);

    /* regression: RSSI tracking afterwards */
    g_mock.next_rssi = -49;
    CHECK(session_track(&g_s, 0, g_now));
    run_ms(1500);
    CHECK(g_s.mode == TrackModeFast && g_last_raw == -49);
    session_stop(&g_s, g_now);
    CHECK(g_fw.state == FwStateIdle);

    /* RSSI search for a station: back to the overview, then search S1 on the AP's channel */
    CHECK(session_sta_resume(&g_s, g_now) == StaStartOk);
    run_ms(1200);
    CHECK(g_fw.state == FwStateStations && g_s.sta.count == 2); /* table kept */
    g_mock.next_rssi_missing = true; /* only injected frames give values */
    CHECK(session_track_station(&g_s, S1, g_now));
    run_ms(100);
    CHECK(g_fw.state == FwStateTracking && !g_mock.sta_on && g_mock.tracking);
    CHECK(memcmp(g_mock.track, S1, 6) == 0);
    for(int k = 0; k < 6; k++) {
        mock_build_hdr(h, 0x08, 0x01, B, S1, B); /* sent by S1: counts */
        mock_radio_frame(h, sizeof(h), (int8_t)(-70 + 4 * k), g_now);
        mock_build_hdr(h, 0x08, 0x02, S1, B, B); /* sent by the AP to S1: must not count */
        mock_radio_frame(h, sizeof(h), -20, g_now);
        run_ms(500);
    }
    CHECK(g_s.state == SessionTracking && g_s.target_is_station);
    CHECK(g_s.filter.peak != RSSI_NONE && g_s.filter.peak <= -50 && g_s.filter.peak >= -70);
    CHECK(g_last_raw == -50); /* last period: only S1's own frame (-70 + 20) */
    /* station silent: values stay missing, the search keeps running (no LISTAP fallback) */
    g_mock.frame_n = 0;
    run_ms(4000);
    CHECK(g_s.state == SessionTracking && g_s.mode == TrackModeFast && g_last_raw == RSSI_NONE);
    session_stop(&g_s, g_now);
    CHECK(g_fw.state == FwStateIdle && !g_mock.tracking);
    g_mock.next_rssi_missing = false;
}

int main(void) {
    test_line_buf();
    test_commands();
    test_format();
    test_state_machine();
    test_beacon();
    test_integration();
    test_sta_track();
    test_sta_commands();
    test_integration_stations();
    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
