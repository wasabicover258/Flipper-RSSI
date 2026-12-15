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
    char sent[32][48];
    int n;
    int samples;
    int16_t last_raw;
} Mock;

static void mock_send(const char* cmd, void* ctx) {
    Mock* m = ctx;
    if(m->n < 32) snprintf(m->sent[m->n++], 48, "%s", cmd);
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

int main(void) {
    test_mac();
    test_ident();
    test_ap_lines();
    test_rssi_lines();
    test_table();
    test_filter();
    test_session_compat();
    test_session_fast();
    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
