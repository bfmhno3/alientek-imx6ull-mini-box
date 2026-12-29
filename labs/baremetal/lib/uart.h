/* Polled driver for UART1, the console: 115200 8N1. */
#ifndef UART_H
#define UART_H

#include <stdbool.h>

/* Needs clock_init() first. */
void uart_init(void);
/* Sends '\r' before every '\n'. */
void uart_putc(char c);
/* Wait until the last bit has left the pin. */
void uart_flush(void);
bool uart_rx_ready(void);
/* Blocks until a character arrives. */
char uart_getc(void);

#endif
