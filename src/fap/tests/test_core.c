/*
 * Host unit tests for the platform independent FAP core:
 * protocol parser, AP table, RSSI filter and session state machine (with a mock board).
 *
 * Build & run: see tests/run_tests.sh
 * SPDX-License-Identifier: MIT
 */
#include "../ap_table.h"
#include "../protocol.h"
#include "../rssi_filter.h"
#include "../session.h"
#include "../sta_table.h"
#include "../beep.h"

#include <stdio.h>
#include <string.h>

static int g_fail = 0, g_pass = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if(c) {                                                          \
            g_pass++;                                                    \
        } else {                                                         \
            g_fail++;                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);          \
        }                                                                \
    } while(0)
#define CHECK_STR(a, b) CHECK(strcmp((a), (b)) == 0)

/* ---------------- protocol ---------------- */

static void test_mac(void) {
    uint8_t m[6];
    char s[18];
    CHECK(wrf_parse_mac("aa:bb:cc:01:02:03", 17, m));
    wrf_format_mac(m, s);
    CHECK_STR(s, "AA:BB:CC:01:02:03");
    CHECK(wrf_parse_mac("AABBCC010203", 12, m));
    CHECK(!wrf_parse_mac("AA:BB:CC:01:02:0G", 17, m));
    CHECK(!wrf_parse_mac("AA:BB:CC:01:02", 14, m));
    CHECK(!wrf_parse_mac("AA BB CC 01 02 03", 17, m));
}

static void test_ident(void) {
    WrfLine l;
    CHECK(wrf_parse_line("IDENT:brand=5GHOST;fw=2.8.0;proto=1;caps=DSEBHLICKR;board=A1;auth=U;uid=A1B2C3D4", &l) == WrfLineIdent);
    CHECK_STR(l.u.ident.brand, "5GHOST");
    CHECK_STR(l.u.ident.fw, "2.8.0");
    CHECK(l.u.ident.proto == 1);
    CHECK_STR(l.u.ident.caps, "DSEBHLICKR");
    CHECK(!wrf_ident_has_feat(&l.u.ident, "rssi_track"));

    CHECK(wrf_parse_line("IDENT:brand=WRF;fw=0.1.0;proto=2;feat=listap,rssi_track\r", &l) == WrfLineIdent);
    CHECK(l.u.ident.proto == 2);
    CHECK(wrf_ident_has_feat(&l.u.ident, "rssi_track"));
    CHECK(wrf_ident_has_feat(&l.u.ident, "listap"));
    CHECK(!wrf_ident_has_feat(&l.u.ident, "rssi"));

    CHECK(wrf_parse_line("IDENT:garbage", &l) == WrfLineMalformed);
    CHECK(wrf_parse_line("IDENT:brand=XXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXX;proto=abc", &l) == WrfLineIdent);
    CHECK(strlen(l.u.ident.brand) == WRF_BRAND_MAX - 1);
    CHECK(l.u.ident.proto == -1);
}

static void test_ap_lines(void) {
    WrfLine l;
    /* documented 7-field format */
    CHECK(wrf_parse_line("AP:0|HomeNet|AA:BB:CC:DD:EE:01|36|4194308|-52|1", &l) == WrfLineAp);
    CHECK_STR(l.u.ap.ssid, "HomeNet");
    CHECK(l.u.ap.channel == 36);
    CHECK(l.u.ap.rssi == -52);
    CHECK(l.u.ap.pmf == 1);
    CHECK(l.u.ap.security == 0x00400004u);
    CHECK_STR(wrf_security_label(l.u.ap.security), "WPA2");
    CHECK(wrf_channel_is_5ghz(l.u.ap.channel));

    /* legacy 6-field format: pmf unknown */
    CHECK(wrf_parse_line("AP:1|Cafe|AABBCCDDEE02|6|0|-70", &l) == WrfLineAp);
    CHECK(l.u.ap.pmf == -1);
    CHECK_STR(wrf_security_label(0), "OPEN");

    /* hidden SSID keeps empty field */
    CHECK(wrf_parse_line("AP:2||AA:BB:CC:DD:EE:03|11|4194308|-80|0", &l) == WrfLineAp);
    CHECK(l.u.ap.hidden);
    CHECK_STR(l.u.ap.ssid, "");
    CHECK(l.u.ap.channel == 11);

    /* '|' inside an unescaped SSID (original firmware does not escape) */
    CHECK(wrf_parse_line("AP:3|a|b|AA:BB:CC:DD:EE:04|1|0|-40|0", &l) == WrfLineAp);
    CHECK_STR(l.u.ap.ssid, "a|b");

    /* non-printable bytes are replaced */
    CHECK(wrf_parse_line("AP:4|Caf\xC3\xA9|AA:BB:CC:DD:EE:05|1|0|-40|0", &l) == WrfLineAp);
    CHECK_STR(l.u.ap.ssid, "Caf??");

    /* wrf/2 percent-encoded SSID */
    CHECK(wrf_parse_line("AP2:5|a%7Cb%25c|AA:BB:CC:DD:EE:06|149|8388612|-61|2", &l) == WrfLineAp);
    CHECK_STR(l.u.ap.ssid, "a|b%c");
    CHECK(l.u.ap.pmf == 2);
    CHECK_STR(wrf_security_label(l.u.ap.security), "WPA3");
    CHECK(wrf_parse_line("AP2:5|bad%7|AA:BB:CC:DD:EE:06|149|0|-61|2", &l) == WrfLineMalformed);

    /* RSSI 0 is not a measurement */
    CHECK(wrf_parse_line("AP:6|Zero|AA:BB:CC:DD:EE:07|1|0|0|0", &l) == WrfLineAp);
    CHECK(l.u.ap.rssi == WRF_RSSI_INVALID);

    /* malformed */
    CHECK(wrf_parse_line("AP:x|n|AA:BB:CC:DD:EE:07|1|0|-50|0", &l) == WrfLineMalformed);
    CHECK(wrf_parse_line("AP:1|n|NOTAMAC|1|0|-50|0", &l) == WrfLineMalformed);
    CHECK(wrf_parse_line("AP:1|n|AA:BB:CC:DD:EE:07|0|0|-50|0", &l) == WrfLineMalformed);
    CHECK(wrf_parse_line("AP:1|n|AA:BB:CC:DD:EE:07|999|0|-50|0", &l) == WrfLineMalformed);
    CHECK(wrf_parse_line("AP:1|n|AA:BB:CC:DD:EE:07|1|0", &l) == WrfLineMalformed);
    CHECK(wrf_parse_line("AP:", &l) == WrfLineMalformed);
    CHECK(wrf_parse_line("AP:1|123456789012345678901234567890123|AA:BB:CC:DD:EE:07|1|0|-50|0", &l) ==
          WrfLineMalformed); /* SSID > 32 bytes */

    /* overlong line */
    char big[400];
    memset(big, 'A', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    memcpy(big, "AP:", 3);
    CHECK(wrf_parse_line(big, &l) == WrfLineMalformed);

    /* other lines */
    CHECK(wrf_parse_line("SCAN:OK", &l) == WrfLineScanOk);
    CHECK(wrf_parse_line("SCAN:OK\r", &l) == WrfLineScanOk);
    CHECK(wrf_parse_line("SCAN:ERR", &l) == WrfLineScanErr);
    CHECK(wrf_parse_line("ERR:UNKNOWN", &l) == WrfLineError);
    CHECK_STR(l.u.error, "UNKNOWN");
    CHECK(wrf_parse_line("APX:0|ht=20|off=0|cc=DE|pc=-1", &l) == WrfLineApExt);
    CHECK(wrf_parse_line("BLE:0|.|AA:BB:CC:DD:EE:FF|-60|0|x", &l) == WrfLineUnknown);
    CHECK(wrf_parse_line("", &l) == WrfLineUnknown);
    CHECK(wrf_parse_line(NULL, &l) == WrfLineMalformed);
}

static void test_rssi_lines(void) {
    WrfLine l;
    uint8_t m[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01};
    char cmd[48];
    CHECK(wrf_cmd_rssi_start(cmd, sizeof(cmd), m, 36) > 0);
    CHECK_STR(cmd, "RSSI_START AA:BB:CC:DD:EE:01 36\n");
    CHECK(wrf_cmd_rssi_start(cmd, 10, m, 36) == 0);

    CHECK(wrf_parse_line("RSSI:AA:BB:CC:DD:EE:01|36|-48|12345", &l) == WrfLineRssi);
    CHECK(l.u.rssi.rssi == -48);
    CHECK(l.u.rssi.fw_ms == 12345);
    CHECK(wrf_parse_line("RSSI:AA:BB:CC:DD:EE:01|36|-|12400", &l) == WrfLineRssi);
    CHECK(l.u.rssi.rssi == WRF_RSSI_INVALID);
    CHECK(wrf_parse_line("RSSI:AA:BB:CC:DD:EE:01|36", &l) == WrfLineMalformed);
    CHECK(wrf_parse_line("RSSI:END", &l) == WrfLineRssiEnd);
    CHECK(wrf_parse_line("PONG", &l) == WrfLinePong);

    /* official 5Ghost firmware: RADAR command (colon-less MAC) and RADAR: stream */
    CHECK(wrf_cmd_radar(cmd, sizeof(cmd), 'W', m, 36) > 0);
    CHECK_STR(cmd, "RADAR W AABBCCDDEE01 36\n");
    CHECK(wrf_cmd_radar(cmd, sizeof(cmd), 'S', m, 149) > 0);
    CHECK_STR(cmd, "RADAR S AABBCCDDEE01 149\n");
    CHECK(wrf_cmd_radar(cmd, sizeof(cmd), 'B', m, 0) == 0); /* BLE not used by this app */
    CHECK(wrf_cmd_radar(cmd, 12, 'W', m, 36) == 0); /* overflow */

    CHECK(wrf_parse_line("RADAR:-57|4|300", &l) == WrfLineRadar);
    CHECK(l.u.radar.rssi == -57 && l.u.radar.pkts == 4 && l.u.radar.age_ms == 300);
    CHECK(wrf_parse_line("RADAR:0|0|120", &l) == WrfLineRadar); /* silent period -> no value */
    CHECK(l.u.radar.rssi == WRF_RSSI_INVALID && l.u.radar.pkts == 0);
    CHECK(wrf_parse_line("RADAR:-120|3|50", &l) == WrfLineRadar); /* frames but implausible level */
    CHECK(l.u.radar.rssi == WRF_RSSI_INVALID);
    CHECK(wrf_parse_line("RADAR:-57|4", &l) == WrfLineMalformed); /* missing field */
    CHECK(wrf_parse_line("RADAR:5|4|300", &l) == WrfLineMalformed); /* rssi out of range */
    CHECK(wrf_parse_line("RADAR:-57|4|700000", &l) == WrfLineMalformed); /* age out of range */
}

/* ---------------- AP table ---------------- */

static WrfAp mkap(uint8_t last, const char* ssid, uint16_t ch, int16_t rssi) {
    WrfAp a;
    memset(&a, 0, sizeof(a));
    uint8_t m[6] = {0x02, 0, 0, 0, 0, last};
    memcpy(a.bssid, m, 6);
    snprintf(a.ssid, sizeof(a.ssid), "%s", ssid);
    a.hidden = ssid[0] == '\0';
    a.channel = ch;
    a.rssi = rssi;
    a.pmf = -1;
    return a;
}

static void test_table(void) {
    static ApTable t;
    ap_table_clear(&t);
    ap_table_begin_scan(&t);
    WrfAp a = mkap(1, "Mesh", 36, -50), b = mkap(2, "Mesh", 6, -70), c = mkap(3, "", 1, -60);
    a.pmf = 1;
    CHECK(ap_table_upsert(&t, &a, 100) == 0);
    CHECK(ap_table_upsert(&t, &b, 100) == 1);
    CHECK(ap_table_upsert(&t, &c, 100) == 2);
    CHECK(t.count == 3); /* same SSID, different BSSID -> separate */

    /* second scan: a seen again hidden, without pmf -> keeps name and pmf */
    ap_table_begin_scan(&t);
    WrfAp a2 = mkap(1, "", 36, -45);
    CHECK(ap_table_upsert(&t, &a2, 200) == 0);
    CHECK_STR(t.e[0].ap.ssid, "Mesh");
    CHECK(t.e[0].ap.pmf == 1);
    CHECK(t.e[0].ap.rssi == -45);
    CHECK(t.e[0].seen_count == 2);

    ap_table_sort(&t, ApSortRssi);
    CHECK(t.e[0].ap.rssi == -45 && t.e[1].ap.rssi == -60 && t.e[2].ap.rssi == -70);
    ap_table_sort(&t, ApSortChannel);
    CHECK(t.e[0].ap.channel == 1);

    ChannelCount cc[16];
    CHECK(ap_table_channel_map(&t, false, cc, 16) == 2);
    CHECK(cc[0].channel == 1 && cc[1].channel == 6);
    CHECK(ap_table_channel_map(&t, true, cc, 16) == 1 && cc[0].channel == 36 && cc[0].count == 1);

    /* expire: b and c unseen for 3 scans */
    ap_table_begin_scan(&t);
    ap_table_begin_scan(&t);
    ap_table_upsert(&t, &a2, 300);
    ap_table_expire(&t, 3);
    CHECK(t.count == 1);

    /* capacity */
    ap_table_clear(&t);
    ap_table_begin_scan(&t);
    for(int i = 0; i < 70; i++) {
        WrfAp x = mkap((uint8_t)i, "x", 1, -50);
        x.bssid[4] = (uint8_t)(i >> 8);
        ap_table_upsert(&t, &x, 0);
    }
    CHECK(t.count == AP_TABLE_MAX);
    CHECK(t.dropped == 70 - AP_TABLE_MAX);
}

/* ---------------- RSSI filter ---------------- */

static void test_filter(void) {
    static RssiFilter f;
    rssi_filter_init(&f, 5, RssiModeMedian, 3);
    CHECK(f.smoothed == RSSI_NONE);
    CHECK(rssi_filter_age_ms(&f, 1000) == UINT32_MAX);

    /* misses never become 0 dBm */
    rssi_filter_add(&f, RSSI_NONE, 100);
    CHECK(f.smoothed == RSSI_NONE && f.peak == RSSI_NONE && f.missed_samples == 1);

    int16_t seq[] = {-70, -72, -20 /* outlier */, -69, -71};
    for(int i = 0; i < 5; i++) rssi_filter_add(&f, seq[i], 200 + i * 100);
    CHECK(f.smoothed == -70); /* median ignores the outlier */
    CHECK(f.last_raw == -71);
    CHECK(rssi_filter_age_ms(&f, 1000) == 400);

    /* a miss keeps the last smoothed value, age grows */
    rssi_filter_add(&f, RSSI_NONE, 700);
    CHECK(f.smoothed == -70);
    CHECK(rssi_filter_age_ms(&f, 1000) == 400);

    /* approaching: trend up, peak follows */
    for(int i = 0; i < 6; i++) rssi_filter_add(&f, (int16_t)(-60 + i), 800 + i * 100);
    CHECK(f.trend == RssiTrendUp);
    CHECK(f.peak == f.smoothed);
    int16_t pk = f.peak;
    for(int i = 0; i < 6; i++) rssi_filter_add(&f, -80, 1500 + i * 100);
    CHECK(f.trend == RssiTrendDown);
    CHECK(f.peak == pk); /* peak hold */
    rssi_filter_reset_peak(&f);
    CHECK(f.peak == f.smoothed);

    /* mean mode */
    rssi_filter_init(&f, 3, RssiModeMean, 3);
    rssi_filter_add(&f, -60, 0);
    rssi_filter_add(&f, -61, 1);
    rssi_filter_add(&f, -63, 2);
    CHECK(f.smoothed == -61);
    rssi_filter_add(&f, -50, 3);
    CHECK(f.smoothed == -58); /* (-61-63-50)/3 = -58 */

    /* flat trend inside hysteresis */
    rssi_filter_init(&f, 2, RssiModeMean, 3);
    for(int i = 0; i < 6; i++) rssi_filter_add(&f, (int16_t)(-60 - (i % 2)), (uint32_t)i);
    CHECK(f.trend == RssiTrendFlat);

    /* history ring wraps */
    rssi_filter_init(&f, 1, RssiModeMedian, 3);
    for(int i = 0; i < 150; i++) rssi_filter_add(&f, (int16_t)(-100 + (i % 50)), (uint32_t)i);
    CHECK(f.hist_count == RSSI_FILTER_HISTORY_LEN);
    RssiSample s;
    CHECK(rssi_filter_history_at(&f, 0, &s, NULL) && s.t_ms == 50);
    CHECK(rssi_filter_history_at(&f, RSSI_FILTER_HISTORY_LEN - 1, &s, NULL) && s.t_ms == 149);
    CHECK(!rssi_filter_history_at(&f, RSSI_FILTER_HISTORY_LEN, &s, NULL));

    CHECK(rssi_bars(RSSI_NONE, 8) == 0);
    CHECK(rssi_bars(-100, 8) == 0);
    CHECK(rssi_bars(-30, 8) == 8);
    CHECK(rssi_bars(-65, 8) == 4);
}

/* ---------------- session with mock board ---------------- */

typedef struct {
    char sent[128][48];
    int n;
    int samples;
    int16_t last_raw;
} Mock;

static void mock_send(const char* cmd, void* ctx) {
    Mock* m = ctx;
    if(m->n < 128) snprintf(m->sent[m->n++], 48, "%s", cmd);
}
static void mock_sample(const uint8_t b[6], uint16_t ch, int16_t raw, uint32_t t, void* ctx) {
    (void)b;
    (void)ch;
    (void)t;
    Mock* m = ctx;
    m->samples++;
    m->last_raw = raw;
}
static const char* last_sent(const Mock* m) {
    return m->n ? m->sent[m->n - 1] : "";
}

static void feed_scan(Session* s, uint32_t t, int target_rssi /* 0 = absent */) {
    session_on_line(s, "AP:0|Mesh|AA:BB:CC:DD:EE:01|36|4194308|-55|1", t);
    session_on_line(s, "AP:1|Mesh|AA:BB:CC:DD:EE:02|6|4194308|-75|0", t);
    if(target_rssi) {
        char line[96];
        snprintf(line, sizeof(line), "AP:2|Target|AA:BB:CC:DD:EE:03|149|8388612|%d|2", target_rssi);
        session_on_line(s, line, t);
    }
    session_on_line(s, "garbage line", t);
    session_on_line(s, "AP:9|broken", t);
    session_on_line(s, "SCAN:OK", t);
}

static void test_session_compat(void) {
    static Session s;
    static Mock m;
    memset(&m, 0, sizeof(m));
    SessionConfig cfg;
    session_default_config(&cfg);
    cfg.track_interval_ms = 1000;
    session_init(&s, &cfg, mock_send, mock_sample, &m);

    /* probing: retries HELLO, then gives up without ident */
    session_probe(&s, 0);
    CHECK_STR(last_sent(&m), "HELLO\n");
    session_tick(&s, 500);
    CHECK(m.n == 2);
    session_on_line(&s, "IDENT:brand=5GHOST;fw=2.9.0;proto=1;caps=DSEBHLICKP", 600);
    CHECK(s.state == SessionIdle && s.have_ident);
    CHECK(!session_fast_mode_available(&s));

    /* scan */
    session_start_scan(&s, 1000);
    CHECK(s.state == SessionScanning);
    CHECK_STR(last_sent(&m), "LISTAP\n");
    feed_scan(&s, 11000, -60);
    CHECK(s.state == SessionApList);
    CHECK(s.table.count == 3);
    CHECK(s.malformed_lines == 1);

    /* track index 2 (target) */
    int idx = -1;
    for(int i = 0; i < s.table.count; i++)
        if(s.table.e[i].ap.bssid[5] == 3) idx = i;
    CHECK(idx >= 0);
    CHECK(session_track(&s, (uint16_t)idx, 12000));
    CHECK(s.state == SessionTracking && s.mode == TrackModeCompat);
    CHECK_STR(last_sent(&m), "LISTAP\n");
    CHECK(m.samples == 1 && m.last_raw == -60); /* seeded from list scan */

    feed_scan(&s, 22000, -50);
    CHECK(m.samples == 2 && m.last_raw == -50);
    int sent_before = m.n;
    session_tick(&s, 22500); /* interval not over: nothing sent */
    CHECK(m.n == sent_before);
    session_tick(&s, 23000);
    CHECK(m.n == sent_before + 1);

    /* target missing in this sweep -> recorded as miss, not 0 dBm */
    feed_scan(&s, 33000, 0);
    CHECK(m.samples == 3 && m.last_raw == RSSI_NONE);
    CHECK(s.filter.smoothed != 0 && s.filter.smoothed != RSSI_NONE);

    /* stop while a sweep is running -> STOPPING until SCAN:OK, no new command */
    session_tick(&s, 34000);
    CHECK_STR(last_sent(&m), "LISTAP\n");
    sent_before = m.n;
    session_stop(&s, 34100);
    CHECK(s.state == SessionStopping);
    session_start_scan(&s, 34200); /* deferred: uses running sweep */
    CHECK(m.n == sent_before);
    CHECK(s.state == SessionScanning);
    feed_scan(&s, 44000, -58);
    CHECK(s.state == SessionApList);

    /* timeouts while tracking -> error after max_timeouts */
    session_track(&s, 0, 50000);
    for(int i = 0; i < 3; i++) {
        uint32_t base = 50000 + (uint32_t)i * 30000;
        session_tick(&s, base + 25000 + 1);
        session_tick(&s, base + 25000 + 1000 + 2);
    }
    CHECK(s.state == SessionError);
    session_stop(&s, 200000);
    CHECK(s.state == SessionApList);

    /* scan timeout with empty table -> error */
    static Session s2;
    session_init(&s2, &cfg, mock_send, mock_sample, &m);
    session_start_scan(&s2, 0);
    session_tick(&s2, 25000);
    CHECK(s2.state == SessionError);

    /* SCAN:ERR during scan with empty table -> error */
    session_init(&s2, &cfg, mock_send, mock_sample, &m);
    session_start_scan(&s2, 0);
    session_on_line(&s2, "SCAN:ERR", 10);
    CHECK(s2.state == SessionError);

    session_shutdown(&s);
    CHECK_STR(last_sent(&m), "STOP\n");
    CHECK(s.state == SessionIdle);
}

static void test_session_fast(void) {
    static Session s;
    static Mock m;
    memset(&m, 0, sizeof(m));
    SessionConfig cfg;
    session_default_config(&cfg);
    session_init(&s, &cfg, mock_send, mock_sample, &m);
    session_probe(&s, 0);
    session_on_line(&s, "IDENT:brand=WRF;fw=0.1.0;proto=2;feat=listap,rssi_track", 10);
    CHECK(session_fast_mode_available(&s));
    session_start_scan(&s, 20);
    feed_scan(&s, 100, -60);
    int idx = 0;
    while(s.table.e[idx].ap.bssid[5] != 3) idx++;
    CHECK(session_track(&s, (uint16_t)idx, 200));
    CHECK(s.mode == TrackModeFast);
    CHECK_STR(last_sent(&m), "RSSI_START AA:BB:CC:DD:EE:03 149\n");
    session_on_line(&s, "RSSI:AA:BB:CC:DD:EE:03|149|-47|1", 300);
    CHECK(m.last_raw == -47);
    session_on_line(&s, "RSSI:AA:BB:CC:DD:EE:99|149|-30|1", 350); /* other BSSID ignored */
    CHECK(m.last_raw == -47);
    session_on_line(&s, "RSSI:AA:BB:CC:DD:EE:03|149|-|2", 400);
    CHECK(m.last_raw == RSSI_NONE);
    int n = m.samples;
    session_tick(&s, 400 + 3000); /* watchdog */
    CHECK(m.samples == n + 1 && m.last_raw == RSSI_NONE);
    session_stop(&s, 4000);
    CHECK_STR(last_sent(&m), "RSSI_STOP\n");
    CHECK(s.state == SessionApList);

    /* firmware rejects RSSI_START -> falls back to LISTAP */
    session_track(&s, (uint16_t)idx, 5000);
    session_on_line(&s, "ERR:RSSI_START:busy", 5100);
    CHECK(s.mode == TrackModeCompat);
    session_tick(&s, 5200);
    CHECK_STR(last_sent(&m), "LISTAP\n");
}

/* ---------------- stations ---------------- */

static void test_sta_lines(void) {
    WrfLine l;
    CHECK(wrf_parse_line("STA2:02:53:49:4D:00:01|DA|D|-58|120|42|9000|120", &l) == WrfLineSta);
    CHECK(l.u.sta.mac[0] == 0x02 && l.u.sta.mac[5] == 0x01);
    CHECK(l.u.sta.flags == (WRF_STA_DATA_TX | WRF_STA_ASSOC));
    CHECK(l.u.sta.last == WRF_STA_DATA_TX);
    CHECK(l.u.sta.rssi == -58 && l.u.sta.rssi_age_ms == 120);
    CHECK(l.u.sta.frames == 42 && l.u.sta.first_ago_ms == 9000 && l.u.sta.last_ago_ms == 120);
    /* no RSSI: station only received */
    CHECK(wrf_parse_line("STA2:12:22:33:44:55:66|R|R|-|-|3|500|20\r", &l) == WrfLineSta);
    CHECK(l.u.sta.rssi == WRF_RSSI_INVALID);
    /* malformed variants */
    CHECK(wrf_parse_line("STA2:12:22:33:44:55:66|R|R|-|10|3|500|20", &l) == WrfLineMalformed); /* rssi/age mismatch */
    CHECK(wrf_parse_line("STA2:12:22:33:44:55:66|RX|R|-|-|3|500|20", &l) == WrfLineMalformed); /* bad letter */
    CHECK(wrf_parse_line("STA2:12:22:33:44:55:66|RR|R|-|-|3|500|20", &l) == WrfLineMalformed); /* repeated */
    CHECK(wrf_parse_line("STA2:12:22:33:44:55:66|R|D|-|-|3|500|20", &l) == WrfLineMalformed); /* last not in flags */
    CHECK(wrf_parse_line("STA2:01:22:33:44:55:66|R|R|-|-|3|500|20", &l) == WrfLineMalformed); /* group address */
    CHECK(wrf_parse_line("STA2:12:22:33:44:55:66|R|R|-|-|3|20|500", &l) == WrfLineMalformed); /* last before first */
    CHECK(wrf_parse_line("STA2:12:22:33:44:55:66|R|R|-|-|0|500|20", &l) == WrfLineMalformed); /* zero frames */
    CHECK(wrf_parse_line("STA2:12:22:33:44:55:66|R|R|-|-|3|500", &l) == WrfLineMalformed); /* missing field */
    CHECK(wrf_parse_line("STA2:12:22:33:44:55:66|R|R|-|-|3|500|20|9", &l) == WrfLineMalformed); /* extra field */
    CHECK(wrf_parse_line("STAS:AA:BB:CC:DD:EE:03|149|4|900|120|0|5000", &l) == WrfLineStaStatus);
    CHECK(l.u.sta_status.channel == 149 && l.u.sta_status.stations == 4 && l.u.sta_status.frames_bss == 120);
    CHECK(wrf_parse_line("STAS:AA:BB:CC:DD:EE:03|0|4|900|120|0|5000", &l) == WrfLineMalformed);
    CHECK(wrf_parse_line("STAS:END", &l) == WrfLineStaEnd);
    /* official firmware STASCAN rows and finish marker */
    CHECK(wrf_parse_line("STA:0|AABBCCDDEEFF|-50|3", &l) == WrfLineStaScan);
    CHECK(l.u.sta_scan.idx == 0 && l.u.sta_scan.rssi == -50 && l.u.sta_scan.frames == 3);
    CHECK(l.u.sta_scan.mac[0] == 0xAA && l.u.sta_scan.mac[5] == 0xFF);
    CHECK(wrf_parse_line("STA:1|AABBCCDDEEFF|-|7", &l) == WrfLineStaScan); /* no rssi yet */
    CHECK(l.u.sta_scan.rssi == WRF_RSSI_INVALID && l.u.sta_scan.frames == 7);
    CHECK(wrf_parse_line("STA:0|01BBCCDDEEFF|-50|3", &l) == WrfLineMalformed); /* group address */
    CHECK(wrf_parse_line("STA:0|AABBCCDDEEFF|-50", &l) == WrfLineMalformed); /* missing field */
    CHECK(wrf_parse_line("STA:OK", &l) == WrfLineStaScanOk);
    CHECK(wrf_parse_line("STAT:anything here", &l) == WrfLineUnknown); /* diagnostic, ignored */
    char b[48];
    uint8_t m[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x03};
    CHECK(wrf_cmd_sta_start(b, sizeof(b), m, 149) > 0);
    CHECK_STR(b, "STA_START AA:BB:CC:DD:EE:03 149\n");
    CHECK(wrf_cmd_sta_start(b, 10, m, 149) == 0);
}

static WrfSta mksta(uint8_t last_byte, uint8_t flags, uint8_t last, int16_t rssi, uint32_t first_ago, uint32_t last_ago) {
    WrfSta s;
    memset(&s, 0, sizeof(s));
    uint8_t m[6] = {0x02, 0x53, 0x49, 0x4D, 0x00, last_byte};
    memcpy(s.mac, m, 6);
    s.flags = flags;
    s.last = last;
    s.rssi = rssi;
    s.rssi_age_ms = 0;
    s.frames = 1;
    s.first_ago_ms = first_ago;
    s.last_ago_ms = last_ago;
    return s;
}

static void test_sta_table(void) {
    static StaTable t;
    sta_table_clear(&t);
    WrfSta a = mksta(1, WRF_STA_DATA_TX, WRF_STA_DATA_TX, -60, 1000, 0);
    CHECK(sta_table_upsert(&t, &a, 100000) == 0);
    CHECK(t.e[0].first_ms == 99000 && t.e[0].last_ms == 100000);
    CHECK(sta_assess(&t.e[0]) == StaAssocLikely);
    CHECK(sta_rssi_fresh(&t.e[0], 100000));
    CHECK(!sta_rssi_fresh(&t.e[0], 100000 + STA_RSSI_FRESH_MS + 1)); /* old value is not "current" */
    /* update without RSSI keeps the older value and its time */
    WrfSta a2 = mksta(1, WRF_STA_DATA_TX | WRF_STA_DATA_RX, WRF_STA_DATA_RX, WRF_RSSI_INVALID, 3000, 0);
    CHECK(sta_table_upsert(&t, &a2, 102000) == 0);
    CHECK(t.count == 1 && t.e[0].rssi == -60 && t.e[0].rssi_ms == 100000);
    /* stable order: new stations append */
    WrfSta b = mksta(2, WRF_STA_PROBE, WRF_STA_PROBE, -80, 0, 0);
    CHECK(sta_table_upsert(&t, &b, 103000) == 1);
    CHECK(sta_assess(&t.e[1]) == StaAssocUncertain);
    WrfSta c = mksta(3, WRF_STA_ASSOC | WRF_STA_AUTH, WRF_STA_ASSOC, WRF_RSSI_INVALID, 0, 0);
    CHECK(sta_table_upsert(&t, &c, 103000) == 2);
    CHECK(sta_assess(&t.e[2]) == StaAssocJoin);
    CHECK(t.e[2].rssi == WRF_RSSI_INVALID && !sta_rssi_fresh(&t.e[2], 103000));
    WrfSta d = mksta(4, WRF_STA_DATA_TX | WRF_STA_LEAVE, WRF_STA_LEAVE, -70, 0, 0);
    CHECK(sta_table_upsert(&t, &d, 103000) == 3);
    CHECK(sta_assess(&t.e[3]) == StaAssocLeft); /* the last event wins over older data frames */
    CHECK(sta_mac_is_random(t.e[0].mac));
    uint8_t g[6] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55};
    CHECK(!sta_mac_is_random(g));
    char fl[7];
    sta_flags_string(WRF_STA_DATA_TX | WRF_STA_LEAVE, fl);
    CHECK_STR(fl, "DL");
    sta_flags_string(0, fl);
    CHECK_STR(fl, "-");
    /* expiry keeps the order of the rest */
    CHECK(sta_table_expire(&t, 99000 + STA_TABLE_MAX_AGE_MS + 3500) == 1); /* entry 0 was last seen at 102000 */
    CHECK(t.count == 3 && t.e[0].mac[5] == 2 && t.e[2].mac[5] == 4);
    /* full table */
    sta_table_clear(&t);
    for(uint8_t i = 0; i < STA_TABLE_MAX; i++) {
        WrfSta x = mksta(i, WRF_STA_PROBE, WRF_STA_PROBE, -80, 0, 0);
        CHECK(sta_table_upsert(&t, &x, 1000) == i);
    }
    WrfSta y = mksta(200, WRF_STA_PROBE, WRF_STA_PROBE, -80, 0, 0);
    CHECK(sta_table_upsert(&t, &y, 1000) == -1 && t.dropped == 1);
    WrfSta z = mksta(5, WRF_STA_DATA_TX, WRF_STA_DATA_TX, -50, 0, 0); /* known MAC still updates */
    CHECK(sta_table_upsert(&t, &z, 1000) == 5);
}

static void test_session_stations(void) {
    static Session s;
    static Mock m;
    memset(&m, 0, sizeof(m));
    SessionConfig cfg;
    session_default_config(&cfg);
    session_init(&s, &cfg, mock_send, mock_sample, &m);

    /* old own firmware (0.1.0) and original firmware: feature disabled */
    session_probe(&s, 0);
    session_on_line(&s, "IDENT:brand=WRF;fw=0.1.0;proto=2;feat=listap,rssi_track", 10);
    session_start_scan(&s, 20);
    feed_scan(&s, 100, -60);
    CHECK(!session_sta_available(&s));
    int n0 = m.n;
    CHECK(session_sta_start(&s, 0, 200) == StaStartUnsupported);
    CHECK(m.n == n0); /* nothing sent */
    session_on_line(&s, "IDENT:brand=5GHOST;fw=2.9.0;proto=1;caps=DSEBHLICKP", 210);
    CHECK(session_sta_start(&s, 0, 220) == StaStartUnsupported);

    /* new firmware */
    session_on_line(&s, "IDENT:brand=WRF;fw=0.2.0;proto=2;feat=listap,rssi_track,sta_scan", 300);
    CHECK(session_sta_available(&s));
    CHECK(session_sta_start(&s, 99, 310) == StaStartInvalid);
    int idx = 0;
    while(s.table.e[idx].ap.bssid[5] != 3) idx++;
    CHECK(session_sta_start(&s, (uint16_t)idx, 400) == StaStartOk);
    CHECK(s.state == SessionStations && s.sta_run == StaRunWaiting);
    CHECK_STR(last_sent(&m), "STA_START AA:BB:CC:DD:EE:03 149\n");
    /* station lines before the first status are ignored (could belong to an older run) */
    session_on_line(&s, "STA2:02:53:49:4D:00:01|D|D|-58|0|1|0|0", 450);
    CHECK(s.sta.count == 0);
    /* status of another BSSID ignored */
    session_on_line(&s, "STAS:AA:BB:CC:DD:EE:99|149|1|10|1|0|900", 500);
    CHECK(!s.sta_have_status);
    session_on_line(&s, "STAS:AA:BB:CC:DD:EE:03|149|0|10|0|0|1000", 1400);
    CHECK(s.sta_run == StaRunActive && s.sta_have_status && s.sta.count == 0); /* empty result is a state */
    session_on_line(&s, "STAS:AA:BB:CC:DD:EE:03|149|2|80|30|0|2000", 2400);
    session_on_line(&s, "STA2:02:53:49:4D:00:01|D|D|-58|100|20|1500|100", 2400);
    session_on_line(&s, "STA2:02:53:49:4D:00:02|R|R|-|-|10|1500|200", 2400);
    session_on_line(&s, "STA2:02:53:49:4D:00:03|P|Q|-|-|1|1500|200", 2400); /* malformed */
    CHECK(s.sta.count == 2 && s.sta_bad_lines == 1);
    CHECK(s.sta.e[0].last_ms == 2300 && s.sta.e[1].rssi == WRF_RSSI_INVALID);

    /* keep-alive PING while the scan runs */
    session_on_line(&s, "STAS:AA:BB:CC:DD:EE:03|149|2|80|30|0|9000", 9400);
    session_tick(&s, 400 + cfg.fast_keepalive_ms);
    CHECK_STR(last_sent(&m), "PING\n");
    /* board unplugged: no status -> NoResponse, table kept */
    session_tick(&s, 9400 + cfg.sta_timeout_ms);
    CHECK(s.sta_run == StaRunNoResponse && s.sta.count == 2);
    /* comes back */
    session_on_line(&s, "STAS:AA:BB:CC:DD:EE:03|149|2|90|31|0|14000", 14000);
    CHECK(s.sta_run == StaRunActive);
    /* firmware ends on its own */
    session_on_line(&s, "STAS:END", 15000);
    CHECK(s.sta_run == StaRunEnded);
    session_on_line(&s, "STAS:AA:BB:CC:DD:EE:03|149|2|90|31|0|15000", 15100);
    CHECK(s.sta_run == StaRunEnded); /* stays ended */
    int sent = m.n;
    session_tick(&s, 15000 + cfg.fast_keepalive_ms + 1);
    CHECK(m.n == sent); /* no PING after the end */

    /* stop: STA_STOP, back to the list, results stay visible */
    session_sta_stop(&s, 16000);
    CHECK_STR(last_sent(&m), "STA_STOP\n");
    CHECK(s.state == SessionApList && s.sta.count == 2);

    /* rejected by the firmware */
    CHECK(session_sta_start(&s, (uint16_t)idx, 17000) == StaStartOk);
    CHECK(s.sta.count == 0);
    session_on_line(&s, "ERR:STA_START:radio", 17100);
    CHECK(s.sta_run == StaRunRejected);
    session_stop(&s, 17200); /* generic stop also ends the station scan */
    CHECK(s.state == SessionApList);

    /* busy: a sweep is still running */
    session_start_scan(&s, 18000);
    CHECK(session_sta_start(&s, 0, 18100) == StaStartInvalid); /* scanning state */
    session_stop(&s, 18200);
    CHECK(s.state == SessionStopping);
    s.state = SessionApList; /* GUI view: list shown while the sweep finishes */
    CHECK(session_sta_start(&s, 0, 18300) == StaStartBusy);
    feed_scan(&s, 19000, -60);

    /* RSSI tracking still works after a station scan (regression) */
    CHECK(session_sta_start(&s, (uint16_t)idx, 20000) == StaStartOk);
    session_sta_stop(&s, 21000);
    idx = 0;
    while(s.table.e[idx].ap.bssid[5] != 3) idx++;
    CHECK(session_track(&s, (uint16_t)idx, 22000));
    CHECK(s.mode == TrackModeFast);
    CHECK_STR(last_sent(&m), "RSSI_START AA:BB:CC:DD:EE:03 149\n");
    session_on_line(&s, "RSSI:AA:BB:CC:DD:EE:03|149|-44|1", 22100);
    CHECK(m.last_raw == -44);
    session_stop(&s, 23000);

    /* shutdown during a station scan stops it */
    CHECK(session_sta_start(&s, (uint16_t)idx, 24000) == StaStartOk);
    session_shutdown(&s);
    CHECK(m.n >= 2 && strcmp(m.sent[m.n - 2], "STA_STOP\n") == 0);
}

static void test_beep(void) {
    BeepTone a, b;
    /* invalid values are silent, never mapped to a tone */
    CHECK(!beep_tone_for_rssi(0, &a));
    CHECK(!beep_tone_for_rssi(-121, &a));
    CHECK(!beep_tone_for_rssi(RSSI_NONE, &a));
    /* ends of the scale, clamped outside */
    CHECK(beep_tone_for_rssi(-95, &a) && a.freq_hz == 440 && a.period_ms == 1200);
    CHECK(beep_tone_for_rssi(-110, &b) && b.freq_hz == a.freq_hz && b.period_ms == a.period_ms);
    CHECK(beep_tone_for_rssi(-35, &a) && a.freq_hz == 1960 && a.period_ms == 90);
    CHECK(beep_tone_for_rssi(-20, &b) && b.freq_hz == 1960 && b.period_ms == 90);
    /* closer (stronger) is always higher and never slower; every 2 dB is audible */
    bool mono = true, audible = true;
    for(int r = -95; r < -35; r++) {
        CHECK(beep_tone_for_rssi((int16_t)r, &a) && beep_tone_for_rssi((int16_t)(r + 1), &b));
        if(b.freq_hz < a.freq_hz || b.period_ms > a.period_ms) mono = false;
        BeepTone c;
        beep_tone_for_rssi((int16_t)(r + 2 > -35 ? -35 : r + 2), &c);
        if(r + 2 <= -35 && c.freq_hz <= a.freq_hz) audible = false;
        if(a.on_ms < 30 || a.on_ms > 60 || a.on_ms >= a.period_ms) mono = false;
    }
    CHECK(mono);
    CHECK(audible);
    /* value age: APs beacon constantly, stations send in bursts */
    CHECK(beep_value_usable(2999, false) && !beep_value_usable(3001, false));
    CHECK(beep_value_usable(7999, true) && !beep_value_usable(8001, true));
}

static void test_session_station_search(void) {
    static Session s;
    static Mock m;
    memset(&m, 0, sizeof(m));
    SessionConfig cfg;
    session_default_config(&cfg);
    session_init(&s, &cfg, mock_send, mock_sample, &m);
    session_probe(&s, 0);
    session_on_line(&s, "IDENT:brand=WRF;fw=0.2.0;proto=2;feat=listap,rssi_track,sta_scan", 10);
    session_start_scan(&s, 20);
    feed_scan(&s, 100, -60);
    int idx = 0;
    while(s.table.e[idx].ap.bssid[5] != 3) idx++;
    const uint8_t sta[6] = {0x02, 0x53, 0x49, 0x4D, 0x00, 0x01};
    /* no station overview yet: nothing to search */
    CHECK(!session_track_station(&s, sta, 150));
    CHECK(session_sta_start(&s, (uint16_t)idx, 200) == StaStartOk);
    session_on_line(&s, "STAS:AA:BB:CC:DD:EE:03|149|1|80|30|0|1000", 1200);
    session_on_line(&s, "STA2:02:53:49:4D:00:01|D|D|-58|100|20|1000|100", 1200);
    CHECK(s.sta.count == 1);

    /* start the search from the station overview: RSSI_START on the AP's channel */
    CHECK(session_track_station(&s, sta, 1300));
    CHECK(s.state == SessionTracking && s.mode == TrackModeFast && s.target_is_station);
    CHECK_STR(last_sent(&m), "RSSI_START 02:53:49:4D:00:01 149\n");
    CHECK(s.target_channel == 149);
    CHECK(s.filter.smoothed == -58); /* fresh value from the overview is the first sample */
    /* the firmware leaves the station mode: its end line and late station lines change nothing */
    session_on_line(&s, "STAS:END", 1350);
    session_on_line(&s, "STA2:02:53:49:4D:00:02|R|R|-|-|1|10|10", 1360);
    CHECK(s.state == SessionTracking && s.sta.count == 1);
    /* values of the station; values of other transmitters are ignored */
    session_on_line(&s, "RSSI:02:53:49:4D:00:01|149|-50|500", 1800);
    session_on_line(&s, "RSSI:AA:BB:CC:DD:EE:03|149|-30|500", 1810);
    session_on_line(&s, "RSSI:02:53:49:4D:00:01|149|-|1000", 2300);
    CHECK(s.filter.peak > -58 && s.filter.peak <= -50); /* peak of the smoothed value */
    /* firmware ends the stream: a station cannot fall back to LISTAP, the stream is restarted */
    int n = m.n;
    session_on_line(&s, "RSSI:END", 2400);
    CHECK(s.mode == TrackModeFast && m.n == n + 1);
    CHECK_STR(last_sent(&m), "RSSI_START 02:53:49:4D:00:01 149\n");
    session_tick(&s, 2400 + cfg.fast_keepalive_ms);
    CHECK_STR(last_sent(&m), "PING\n");
    /* stop and continue the overview of the same AP without losing the table */
    session_stop(&s, 20000);
    CHECK_STR(last_sent(&m), "RSSI_STOP\n");
    CHECK(s.state == SessionApList);
    CHECK(session_sta_resume(&s, 20010) == StaStartOk);
    CHECK_STR(last_sent(&m), "STA_START AA:BB:CC:DD:EE:03 149\n");
    CHECK(s.state == SessionStations && s.sta.count == 1);
    /* rejected by the firmware: error, no sweep fallback */
    CHECK(session_track_station(&s, sta, 21000));
    n = m.n;
    session_on_line(&s, "ERR:RSSI_START:radio", 21100);
    CHECK(s.state == SessionError && m.n == n);
    session_stop(&s, 21200);
    CHECK(s.state == SessionApList);
    /* an AP search afterwards is a normal AP search again (regression) */
    CHECK(session_track(&s, (uint16_t)idx, 22000));
    CHECK(!s.target_is_station);
    CHECK_STR(last_sent(&m), "RSSI_START AA:BB:CC:DD:EE:03 149\n");
    session_stop(&s, 22100);

    /* firmware without streaming: no station search */
    session_on_line(&s, "IDENT:brand=WRF;fw=0.2.0;proto=2;feat=listap,sta_scan", 23000);
    CHECK(session_sta_resume(&s, 23010) == StaStartOk);
    CHECK(!session_track_station(&s, sta, 23020));
    CHECK(s.state == SessionStations);
}

/* ---------------- official 5Ghost firmware (RADAR + STASCAN) ---------------- */

/* The official firmware advertises proto=1 and single-letter caps; 'R' adds Signal Radar. */
static void feed_ident_official(Session* s, uint32_t t) {
    session_on_line(s, "IDENT:brand=5GHOST;fw=3.0.0;proto=1;caps=DSEBHLICKR", t);
}

static void test_session_radar(void) {
    static Session s;
    static Mock m;
    memset(&m, 0, sizeof(m));
    SessionConfig cfg;
    session_default_config(&cfg);
    session_init(&s, &cfg, mock_send, mock_sample, &m);
    session_probe(&s, 0);
    feed_ident_official(&s, 10);
    CHECK(session_fast_mode_available(&s));
    CHECK_STR(session_rssi_backend_name(&s), "radar (RADAR)");

    session_start_scan(&s, 20);
    feed_scan(&s, 100, -60);
    int idx = 0;
    while(s.table.e[idx].ap.bssid[5] != 3) idx++;

    /* AP RSSI search uses RADAR W, not RSSI_START */
    CHECK(session_track(&s, (uint16_t)idx, 200));
    CHECK(s.mode == TrackModeRadar);
    CHECK_STR(last_sent(&m), "RADAR W AABBCCDDEE03 149\n");
    session_on_line(&s, "RADAR:-47|6|100", 300);
    CHECK(m.last_raw == -47);
    session_on_line(&s, "RADAR:0|0|200", 400); /* silent period -> miss */
    CHECK(m.last_raw == RSSI_NONE);
    int n = m.samples;
    session_tick(&s, 400 + 3000); /* watchdog records a miss on silence */
    CHECK(m.samples == n + 1 && m.last_raw == RSSI_NONE);
    /* no PING keep-alive in radar mode (official fw may not implement it) */
    int before = m.n;
    session_tick(&s, 400 + 3000 + cfg.fast_keepalive_ms + 1);
    CHECK(m.n == before + 0 || strcmp(last_sent(&m), "PING\n") != 0);

    /* stop ends the RADAR stream with STOP */
    session_stop(&s, 9000);
    CHECK_STR(last_sent(&m), "STOP\n");
    CHECK(s.state == SessionApList);

    /* RADAR rejected for an AP -> fall back to LISTAP sweeps */
    session_track(&s, (uint16_t)idx, 10000);
    CHECK(s.mode == TrackModeRadar);
    session_on_line(&s, "ERR:RADAR:radio", 10100);
    CHECK(s.mode == TrackModeCompat);
    session_tick(&s, 10200);
    CHECK_STR(last_sent(&m), "LISTAP\n");
}

static void test_session_stations_stock(void) {
    static Session s;
    static Mock m;
    memset(&m, 0, sizeof(m));
    SessionConfig cfg;
    session_default_config(&cfg);
    session_init(&s, &cfg, mock_send, mock_sample, &m);

    /* official 2.9.0 (no 'R'): station overview not offered */
    session_probe(&s, 0);
    session_on_line(&s, "IDENT:brand=5GHOST;fw=2.9.0;proto=1;caps=DSEBHLICKP", 10);
    session_start_scan(&s, 20);
    feed_scan(&s, 100, -60);
    CHECK(!session_sta_available(&s));

    /* official 3.0.0 (cap 'R'): one-shot STASCAN client list */
    feed_ident_official(&s, 200);
    CHECK(session_sta_available(&s));
    int idx = 0;
    while(s.table.e[idx].ap.bssid[5] != 3) idx++;
    CHECK(session_sta_start(&s, (uint16_t)idx, 300) == StaStartOk);
    CHECK(s.state == SessionStations && s.sta_run == StaRunWaiting && s.sta_stock);
    CHECK_STR(last_sent(&m), "STASCAN AABBCCDDEE03 149 8\n");

    session_on_line(&s, "STA:0|02BBCCDDEE01|-58|20", 400);
    session_on_line(&s, "STAT:diagnostic", 400); /* ignored */
    session_on_line(&s, "STA:1|02BBCCDDEE02|-|5", 400); /* no rssi yet */
    session_on_line(&s, "STA:2|FFBBCCDDEE03|-70|1", 400); /* group address -> malformed */
    CHECK(s.sta.count == 2 && s.sta_bad_lines == 1 && s.sta_run == StaRunActive);
    CHECK(s.sta.e[0].rssi == -58 && s.sta.e[1].rssi == WRF_RSSI_INVALID);
    session_on_line(&s, "STA:OK", 450);
    CHECK(s.sta_run == StaRunEnded && s.sta.count == 2);

    /* no PING / no NoResponse timeout for the one-shot scan */
    int before = m.n;
    session_tick(&s, 450 + cfg.sta_timeout_ms + cfg.fast_keepalive_ms + 1);
    CHECK(m.n == before && s.sta_run == StaRunEnded);

    /* station RSSI search uses RADAR S */
    uint8_t mac[6] = {0x02, 0xBB, 0xCC, 0xDD, 0xEE, 0x01};
    CHECK(session_track_station(&s, mac, 2000));
    CHECK(s.state == SessionTracking && s.mode == TrackModeRadar && s.target_is_station);
    CHECK_STR(last_sent(&m), "RADAR S 02BBCCDDEE01 149\n");
    session_on_line(&s, "RADAR:-52|3|80", 2100);
    CHECK(m.last_raw == -52);
    /* a rejected station search is a hard error (cannot fall back to sweeps for a client) */
    session_on_line(&s, "ERR:RADAR:radio", 2200);
    CHECK(s.state == SessionError);

    /* resume re-runs STASCAN, keeping the table */
    session_stop(&s, 2300);
    CHECK(session_sta_resume(&s, 2400) == StaStartOk);
    CHECK(s.sta.count == 2 && s.sta_stock);
    CHECK_STR(last_sent(&m), "STASCAN AABBCCDDEE03 149 8\n");

    /* stop goes back to the AP list, table stays visible */
    session_sta_stop(&s, 2500);
    CHECK_STR(last_sent(&m), "STOP\n");
    CHECK(s.state == SessionApList && s.sta.count == 2);

    /* STASCAN rejected (older/unsupported firmware answers ERR) */
    CHECK(session_sta_start(&s, (uint16_t)idx, 3000) == StaStartOk);
    session_on_line(&s, "ERR:STASCAN:busy", 3100);
    CHECK(s.sta_run == StaRunRejected);
}

int main(void) {
    test_mac();
    test_ident();
    test_ap_lines();
    test_rssi_lines();
    test_table();
    test_filter();
    test_session_compat();
    test_session_fast();
    test_sta_lines();
    test_sta_table();
    test_session_stations();
    test_session_radar();
    test_session_stations_stock();
    test_beep();
    test_session_station_search();
    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
