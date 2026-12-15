/*
 * WiFi RSSI Finder – UART client. See uart_client.h.
 * SPDX-License-Identifier: MIT
 */
#include "uart_client.h"
#include "protocol.h"

#include <expansion/expansion.h>
#include <furi.h>
#include <furi_hal.h>
#include <string.h>

#define RX_STREAM_SIZE 1024u

typedef enum {
    WorkerEvtStop = (1 << 0),
    WorkerEvtRx = (1 << 1),
} WorkerEvt;

struct UartClient {
    FuriHalSerialHandle* serial;
    Expansion* expansion;
    FuriStreamBuffer* rx_stream;
    FuriThread* worker;
    UartLineCallback cb;
    void* ctx;
    char line[WRF_LINE_MAX + 1];
    size_t line_len;
    bool discarding; /* current line is too long, skip to next '\n' */
    bool init_by_app; /* we enabled the USART bus and must deinit it */
    volatile uint32_t dropped_lines;
    volatile uint32_t rx_overflows;
};

static void rx_isr(FuriHalSerialHandle* handle, FuriHalSerialRxEvent event, void* context) {
    UartClient* c = context;
    if(event & FuriHalSerialRxEventData) {
        uint8_t b = furi_hal_serial_async_rx(handle);
        if(furi_stream_buffer_send(c->rx_stream, &b, 1, 0) != 1) c->rx_overflows++;
        furi_thread_flags_set(furi_thread_get_id(c->worker), WorkerEvtRx);
    }
}

static void handle_byte(UartClient* c, uint8_t b) {
    if(b == '\n') {
        if(!c->discarding && c->line_len > 0) {
            c->line[c->line_len] = '\0';
            if(c->cb) c->cb(c->line, c->ctx);
        }
        c->line_len = 0;
        c->discarding = false;
        return;
    }
    if(c->discarding) return;
    if(b == '\0') b = '?'; /* never let a NUL truncate a line silently */
    if(c->line_len >= WRF_LINE_MAX) {
        c->discarding = true;
        c->line_len = 0;
        c->dropped_lines++;
        return;
    }
    c->line[c->line_len++] = (char)b;
}

static int32_t worker(void* context) {
    UartClient* c = context;
    uint8_t buf[64];
    for(;;) {
        uint32_t ev = furi_thread_flags_wait(WorkerEvtStop | WorkerEvtRx, FuriFlagWaitAny, FuriWaitForever);
        if(ev & FuriFlagError) continue;
        if(ev & WorkerEvtStop) break;
        size_t n;
        while((n = furi_stream_buffer_receive(c->rx_stream, buf, sizeof(buf), 0)) > 0) {
            for(size_t i = 0; i < n; i++) handle_byte(c, buf[i]);
        }
    }
    return 0;
}

UartClient* uart_client_alloc(uint32_t baud, UartLineCallback cb, void* ctx) {
    UartClient* c = malloc(sizeof(UartClient));
    memset(c, 0, sizeof(*c));
    c->cb = cb;
    c->ctx = ctx;

    /* Expansion must release the USART before we can acquire it. */
    c->expansion = furi_record_open(RECORD_EXPANSION);
    expansion_disable(c->expansion);

    c->serial = furi_hal_serial_control_acquire(FuriHalSerialIdUsart);
    if(!c->serial) {
        expansion_enable(c->expansion);
        furi_record_close(RECORD_EXPANSION);
        free(c);
        return NULL;
    }
    /* The bus may already be enabled (e.g. by the system log); init only if not. */
    c->init_by_app = !furi_hal_bus_is_enabled(FuriHalBusUSART1);
    if(c->init_by_app) furi_hal_serial_init(c->serial, baud);
    furi_hal_serial_set_br(c->serial, baud);

    c->rx_stream = furi_stream_buffer_alloc(RX_STREAM_SIZE, 1);
    c->worker = furi_thread_alloc_ex("WrfUartRx", 1024, worker, c);
    furi_thread_start(c->worker);
    furi_hal_serial_async_rx_start(c->serial, rx_isr, c, false);
    return c;
}

void uart_client_free(UartClient* c) {
    if(!c) return;
    furi_hal_serial_async_rx_stop(c->serial);
    furi_thread_flags_set(furi_thread_get_id(c->worker), WorkerEvtStop);
    furi_thread_join(c->worker);
    furi_thread_free(c->worker);
    if(c->init_by_app) furi_hal_serial_deinit(c->serial);
    furi_hal_serial_control_release(c->serial);
    furi_stream_buffer_free(c->rx_stream);
    expansion_enable(c->expansion);
    furi_record_close(RECORD_EXPANSION);
    free(c);
}

void uart_client_send(UartClient* c, const char* data) {
    if(!c || !data) return;
    size_t n = strlen(data);
    if(n) {
        furi_hal_serial_tx(c->serial, (const uint8_t*)data, n);
        furi_hal_serial_tx_wait_complete(c->serial);
    }
}

uint32_t uart_client_dropped_lines(const UartClient* c) {
    return c ? c->dropped_lines : 0;
}

uint32_t uart_client_rx_overflows(const UartClient* c) {
    return c ? c->rx_overflows : 0;
}
