/*
 * WiFi RSSI Finder – settings and CSV logs. See storage.h.
 * SPDX-License-Identifier: MIT
 */
#include "storage.h"
#include "protocol.h"
#include "rssi_filter.h"

#include <furi.h>
#include <furi_hal_rtc.h>
#include <storage/storage.h>
#include <stdio.h>
#include <string.h>

#define SETTINGS_PATH APP_DATA_PATH("settings.txt")
#define SETTINGS_VER  1

void wrf_settings_defaults(WrfSettings* s) {
    s->filter_window = 5;
    s->filter_mode = RssiModeMedian;
    s->interval_s = 0;
    s->scan_three_rounds = false;
    s->csv_log = false;
    s->debug = false;
    s->allow_fast = true;
    s->sound = true;
}

static bool parse_kv(const char* line, const char* key, long* out) {
    size_t kl = strlen(key);
    if(strncmp(line, key, kl) != 0 || line[kl] != '=') return false;
    const char* p = line + kl + 1;
    long v = 0;
    bool any = false;
    while(*p >= '0' && *p <= '9') {
        v = v * 10 + (*p - '0');
        if(v > 100000) return false;
        p++;
        any = true;
    }
    if(!any) return false;
    *out = v;
    return true;
}

bool wrf_settings_load(WrfSettings* s) {
    wrf_settings_defaults(s);
    Storage* st = furi_record_open(RECORD_STORAGE);
    File* f = storage_file_alloc(st);
    bool ok = false;
    if(storage_file_open(f, SETTINGS_PATH, FSAM_READ, FSOM_OPEN_EXISTING)) {
        char buf[256];
        size_t n = storage_file_read(f, buf, sizeof(buf) - 1);
        buf[n] = '\0';
        char* line = buf;
        while(line && *line) {
            char* nl = strchr(line, '\n');
            if(nl) *nl = '\0';
            long v;
            if(parse_kv(line, "window", &v) && v >= 1 && v <= (long)RSSI_FILTER_WINDOW_MAX) s->filter_window = (uint8_t)v;
            if(parse_kv(line, "mode", &v) && v <= 1) s->filter_mode = (uint8_t)v;
            if(parse_kv(line, "interval", &v) && v <= 600) s->interval_s = (uint16_t)v;
            if(parse_kv(line, "rounds3", &v)) s->scan_three_rounds = v != 0;
            if(parse_kv(line, "csv", &v)) s->csv_log = v != 0;
            if(parse_kv(line, "debug", &v)) s->debug = v != 0;
            if(parse_kv(line, "fast", &v)) s->allow_fast = v != 0;
            if(parse_kv(line, "sound", &v)) s->sound = v != 0;
            line = nl ? nl + 1 : NULL;
        }
        ok = true;
    }
    storage_file_close(f);
    storage_file_free(f);
    furi_record_close(RECORD_STORAGE);
    return ok;
}

bool wrf_settings_save(const WrfSettings* s) {
    Storage* st = furi_record_open(RECORD_STORAGE);
    storage_common_mkdir(st, STORAGE_APP_DATA_PATH_PREFIX);
    File* f = storage_file_alloc(st);
    bool ok = false;
    if(storage_file_open(f, SETTINGS_PATH, FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
        char buf[160];
        int n = snprintf(
            buf,
            sizeof(buf),
            "ver=%d\nwindow=%u\nmode=%u\ninterval=%u\nrounds3=%d\ncsv=%d\ndebug=%d\nfast=%d\nsound=%d\n",
            SETTINGS_VER,
            s->filter_window,
            s->filter_mode,
            s->interval_s,
            s->scan_three_rounds,
            s->csv_log,
            s->debug,
            s->allow_fast,
            s->sound);
        ok = n > 0 && storage_file_write(f, buf, (size_t)n) == (size_t)n;
    }
    storage_file_close(f);
    storage_file_free(f);
    furi_record_close(RECORD_STORAGE);
    return ok;
}

struct WrfCsv {
    Storage* storage;
    File* file;
    char name[48];
};

WrfCsv* wrf_csv_open(const char* ssid, const uint8_t bssid[6]) {
    WrfCsv* c = malloc(sizeof(WrfCsv));
    memset(c, 0, sizeof(*c));
    c->storage = furi_record_open(RECORD_STORAGE);
    storage_common_mkdir(c->storage, STORAGE_APP_DATA_PATH_PREFIX);
    DateTime dt;
    furi_hal_rtc_get_datetime(&dt);
    snprintf(
        c->name,
        sizeof(c->name),
        "track_%04u%02u%02u_%02u%02u%02u.csv",
        dt.year,
        dt.month,
        dt.day,
        dt.hour,
        dt.minute,
        dt.second);
    char path[96];
    snprintf(path, sizeof(path), "%s/%s", STORAGE_APP_DATA_PATH_PREFIX, c->name);
    c->file = storage_file_alloc(c->storage);
    if(!storage_file_open(c->file, path, FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
        storage_file_free(c->file);
        furi_record_close(RECORD_STORAGE);
        free(c);
        return NULL;
    }
    char mac[18];
    wrf_format_mac(bssid, mac);
    char hdr[160];
    /* SSID goes into a comment line; quotes and commas are replaced to keep the CSV valid */
    char safe[WRF_SSID_BUF];
    snprintf(safe, sizeof(safe), "%s", ssid ? ssid : "");
    for(char* p = safe; *p; p++)
        if(*p == '"' || *p == ',' || *p == '\n') *p = '_';
    int n = snprintf(
        hdr,
        sizeof(hdr),
        "# WiFi RSSI Finder; target %s; ssid %s; RSSI is not a distance\n"
        "t_ms,target,channel,rssi_raw,rssi_smoothed,valid\n",
        mac,
        safe);
    if(n > 0) storage_file_write(c->file, hdr, (size_t)n);
    return c;
}

void wrf_csv_write(WrfCsv* c, uint32_t t_ms, const uint8_t bssid[6], uint16_t channel, int16_t raw, int16_t smoothed) {
    if(!c) return;
    char mac[18];
    wrf_format_mac(bssid, mac);
    char line[96];
    int n;
    if(raw == RSSI_NONE) {
        n = snprintf(line, sizeof(line), "%lu,%s,%u,,,0\n", (unsigned long)t_ms, mac, channel);
    } else {
        n = snprintf(
            line, sizeof(line), "%lu,%s,%u,%d,%d,1\n", (unsigned long)t_ms, mac, channel, raw, smoothed);
    }
    if(n > 0) storage_file_write(c->file, line, (size_t)n);
}

void wrf_csv_close(WrfCsv* c) {
    if(!c) return;
    storage_file_close(c->file);
    storage_file_free(c->file);
    furi_record_close(RECORD_STORAGE);
    free(c);
}

const char* wrf_csv_name(const WrfCsv* c) {
    return c ? c->name : "";
}
