#include <stddef.h>
#include <stdint.h>

#include "clock.h"
#include "printf.h"
#include "uart.h"

static void read_line(char *line, size_t size)
{
	size_t len = 0;

	for (;;) {
		char c = uart_getc();

		if (c == '\r' || c == '\n')
			break;
		if (len < size - 1) {
			line[len++] = c;
			uart_putc(c);
		}
	}
	line[len] = '\0';
	uart_putc('\n');
}

int main(void)
{
	char line[64];

	clock_init();
	uart_init();

	printf("arm %lu\n", clock_arm_hz());
	printf("ipg %lu\n", clock_ipg_hz());
	printf("perclk %lu\n", clock_perclk_hz());
	printf("uart %lu\n", clock_uart_hz());

	printf("printf: [%c] [%s] [%d] [%d] [%u] [%x] [%08x] [%5d] [%p] [%%]\n",
	       'A', "hello", -42, -2147483647 - 1, 4294967295u, 0xbeefu, 42u,
	       -7, (void *)0x00908000);

	for (;;) {
		printf("> ");
		read_line(line, sizeof(line));
		printf("you typed: %s\n", line);
	}
}
