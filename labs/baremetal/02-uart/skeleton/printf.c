#include <stdarg.h>

#include "printf.h"
#include "uart.h"

void printf(const char *fmt, ...)
{
	va_list args;

	va_start(args, fmt);
	/*
	 * TODO(lab): send fmt with uart_putc(), replacing %c %s %d %u %x %p %%.
	 * Also handle the length l, a field width and the flag 0.
	 */
	(void)fmt;
	va_end(args);
}
