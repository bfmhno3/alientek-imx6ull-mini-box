/* UART1. Reference manual chapter 55, "UART". */
#include <stdint.h>

#include "io.h"
#include "uart.h"

/* TODO(lab): define the CCM, IOMUXC and UART1 registers you need */

void uart_init(void)
{
	/* TODO(lab): enable the UART1 clock */
	/* TODO(lab): mux the TX and RX pads, set pad control and input select
	 */
	/* TODO(lab): reset the module, set the baud rate and frame format */
}

void uart_flush(void)
{
	/* TODO(lab): wait for the transmitter to finish */
}

void uart_putc(char c)
{
	/* TODO(lab): '\n' needs a '\r'; wait for room, then send */
	(void)c;
}

bool uart_rx_ready(void)
{
	/* TODO(lab): is there a received character? */
	return false;
}

char uart_getc(void)
{
	/* TODO(lab): wait for a character and return it */
	return 0;
}
