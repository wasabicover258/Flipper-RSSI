/*
 * WiFi RSSI Finder – UART client for the GPIO header USART (pins 13 TX / 14 RX).
 *
 * - Disables the Expansion service before acquiring the USART and re-enables it on free
 *   (required on current firmware, see docs/PHASE0_AUDIT.md section 3).
 * - Bytes are moved from the RX interrupt into a stream buffer; a worker thread
 *   assembles '\n'-terminated lines. Overlong lines are dropped as a whole.
 * - The line callback is invoked from the worker thread.
 *
 * Own implementation (MIT). Not derived from the original uart_helper.c.
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct UartClient UartClient;
typedef void (*UartLineCallback)(const char* line, void* ctx);

#define UART_CLIENT_BAUD 115200u /* original 5Ghost firmware, uart_helper.c:170 */

/* Returns NULL if the USART is busy (e.g. used by another app or the CLI). */
UartClient* uart_client_alloc(uint32_t baud, UartLineCallback cb, void* ctx);
void uart_client_free(UartClient* c);
void uart_client_send(UartClient* c, const char* data);

/* Diagnostic counters. */
uint32_t uart_client_dropped_lines(const UartClient* c);
uint32_t uart_client_rx_overflows(const UartClient* c);
