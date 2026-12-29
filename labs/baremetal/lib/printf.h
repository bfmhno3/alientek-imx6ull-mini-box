/* A small printf on top of uart_putc(). */
#ifndef PRINTF_H
#define PRINTF_H

/* %c %s %d %u %x %p %%, the length l, a field width and the flag 0. */
void printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif
