/* UART1 on the UART1_TX_DATA and UART1_RX_DATA pads. Reference manual
 * chapter 55. */
#include <stdint.h>

#include "io.h"
#include "uart.h"

#define CCM_CCGR5 REG32(0x020C407C)

#define IOMUXC_MUX_UART1_TX_DATA REG32(0x020E0084)
#define IOMUXC_MUX_UART1_RX_DATA REG32(0x020E0088)
#define IOMUXC_PAD_UART1_TX_DATA REG32(0x020E0310)
#define IOMUXC_PAD_UART1_RX_DATA REG32(0x020E0314)
#define IOMUXC_UART1_RX_DATA_SELECT_INPUT REG32(0x020E0624)

#define UART1_BASE 0x02020000
#define URXD REG32(UART1_BASE + 0x00)
#define UTXD REG32(UART1_BASE + 0x40)
#define UCR1 REG32(UART1_BASE + 0x80)
#define UCR2 REG32(UART1_BASE + 0x84)
#define UCR3 REG32(UART1_BASE + 0x88)
#define UFCR REG32(UART1_BASE + 0x90)
#define USR2 REG32(UART1_BASE + 0x98)
#define UBIR REG32(UART1_BASE + 0xA4)
#define UBMR REG32(UART1_BASE + 0xA8)
#define UTS REG32(UART1_BASE + 0xB4)

#define USR2_RDR (1u << 0)
#define USR2_TXDC (1u << 3)
#define UTS_TXFULL (1u << 4)
#define UCR2_SRST (1u << 0)
#define UCR3_RXDMUXSEL (1u << 2)

void uart_init(void)
{
	CCM_CCGR5 |= 3u << 24; /* CG12: UART1 clock always on */

	IOMUXC_MUX_UART1_TX_DATA = 0; /* ALT0 */
	IOMUXC_MUX_UART1_RX_DATA = 0;
	IOMUXC_PAD_UART1_TX_DATA = 0x1B0B1; /* as in the mainline EVK dts */
	IOMUXC_PAD_UART1_RX_DATA = 0x1B0B1;
	/* Route the RX_DATA pad, and no other, to the UART1 receiver. */
	IOMUXC_UART1_RX_DATA_SELECT_INPUT = 3;

	/* Let whatever is still being sent finish, then reset the module. */
	uart_flush();
	UCR1 = 0;
	UCR2 = 0;
	while (!(UCR2 & UCR2_SRST))
		;

	/*
	 * baud = ref / 16 * (UBIR + 1) / (UBMR + 1), with ref = 80 MHz / 1:
	 * 80000000 / 16 * 72 / 3125 = 115200. UBIR must be written first.
	 */
	UFCR = 0xA81; /* RFDIV = 5: divide the reference by 1 */
	UBIR = 71;
	UBMR = 3124;

	UCR3 |= UCR3_RXDMUXSEL; /* required on this SoC */
	UCR2 = 0x4027;		/* IRTS, 8 bits, TXEN, RXEN, not in reset */
	UCR1 = 1;		/* UARTEN */
}

void uart_flush(void)
{
	while (!(USR2 & USR2_TXDC))
		;
}

void uart_putc(char c)
{
	if (c == '\n')
		uart_putc('\r');

	while (UTS & UTS_TXFULL)
		;
	UTXD = (unsigned char)c;
}

bool uart_rx_ready(void)
{
	return USR2 & USR2_RDR;
}

char uart_getc(void)
{
	while (!uart_rx_ready())
		;
	return URXD & 0xff;
}
