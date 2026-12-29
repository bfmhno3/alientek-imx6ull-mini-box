#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#include "printf.h"
#include "uart.h"

static void print_chars(const char *s, int len)
{
	while (len--)
		uart_putc(*s++);
}

static void print_fill(char fill, int count)
{
	while (count-- > 0)
		uart_putc(fill);
}

static void print_number(uint32_t value, uint32_t base, bool negative,
			 int width, char fill)
{
	char digits[10]; /* 4294967295 */
	int len = 0;

	do {
		digits[sizeof(digits) - ++len] =
		    "0123456789abcdef"[value % base];
		value /= base;
	} while (value);

	width -= len + negative;
	/* Spaces go before the sign, zeros after it. */
	if (fill == ' ')
		print_fill(' ', width);
	if (negative)
		uart_putc('-');
	if (fill == '0')
		print_fill('0', width);
	print_chars(digits + sizeof(digits) - len, len);
}

void printf(const char *fmt, ...)
{
	va_list args;

	va_start(args, fmt);
	for (; *fmt; fmt++) {
		const char *start = fmt;
		char fill = ' ';
		bool is_long = false;
		int width = 0;

		if (*fmt != '%') {
			uart_putc(*fmt);
			continue;
		}

		if (*++fmt == '0') {
			fill = '0';
			fmt++;
		}
		while (*fmt >= '0' && *fmt <= '9')
			width = width * 10 + *fmt++ - '0';
		if (*fmt == 'l') {
			is_long = true;
			fmt++;
		}

		switch (*fmt) {
		case 'c':
			print_fill(' ', width - 1);
			uart_putc(va_arg(args, int));
			break;
		case 's': {
			const char *s = va_arg(args, const char *);
			int len = 0;

			while (s[len])
				len++;
			print_fill(' ', width - len);
			print_chars(s, len);
			break;
		}
		case 'd': {
			int32_t n =
			    is_long ? va_arg(args, long) : va_arg(args, int);
			/* 0u - n is also right for INT32_MIN. */
			uint32_t magnitude =
			    n < 0 ? 0u - (uint32_t)n : (uint32_t)n;

			print_number(magnitude, 10, n < 0, width, fill);
			break;
		}
		case 'u':
		case 'x': {
			uint32_t n = is_long ? va_arg(args, unsigned long)
					     : va_arg(args, unsigned int);

			print_number(n, *fmt == 'u' ? 10 : 16, false, width,
				     fill);
			break;
		}
		case 'p':
			print_chars("0x", 2);
			print_number((uintptr_t)va_arg(args, void *), 16, false,
				     8, '0');
			break;
		case '%':
			uart_putc('%');
			break;
		default:
			/* Print an unknown conversion as it was written. */
			while (start <= fmt && *start)
				uart_putc(*start++);
			if (!*fmt)
				fmt--;
			break;
		}
	}
	va_end(args);
}
