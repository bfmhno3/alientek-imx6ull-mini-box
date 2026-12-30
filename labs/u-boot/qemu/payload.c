/* A stand-in for the kernel: show what U-Boot passed in the device tree. */
#include "uart.h"
#include <stdint.h>

#define FDT_BEGIN_NODE 1
#define FDT_END_NODE 2
#define FDT_PROP 3
#define FDT_NOP 4

static void print(const char *s)
{
	while (*s)
		uart_putc(*s++);
}

static int same(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

static uint32_t be32(const uint32_t *p)
{
	return __builtin_bswap32(*p);
}

/* Print a string property of the root node or of /chosen. */
static void show(const uint32_t *fdt, const char *node, const char *name)
{
	const uint32_t *p = fdt + be32(fdt + 2) / 4;
	const char *strings = (const char *)fdt + be32(fdt + 3);
	const char *at = "";
	int depth = 0;

	for (;;) {
		uint32_t token = be32(p++);

		if (token == FDT_BEGIN_NODE) {
			const char *s = (const char *)p;
			uint32_t len = 0;

			while (s[len])
				len++;
			depth++;
			at = s;
			p += len / 4 + 1;
		} else if (token == FDT_END_NODE) {
			depth--;
			at = "?";
		} else if (token == FDT_PROP) {
			uint32_t len = be32(p);

			if (depth == (*node ? 2 : 1) && same(at, node) &&
			    same(strings + be32(p + 1), name)) {
				print("payload: ");
				print(name);
				print("=");
				print((const char *)(p + 2));
				print("\n");
				return;
			}
			p += 2 + (len + 3) / 4;
		} else if (token != FDT_NOP) {
			break;
		}
	}
	print("payload: no ");
	print(name);
	print("\n");
}

void payload_main(uint32_t r0, uint32_t r1, const uint32_t *r2)
{
	(void)r1;
	print(r0 == 0 ? "\npayload: r0 ok\n" : "\npayload: r0 bad\n");
	if (be32(r2) != 0xd00dfeed) {
		print("payload: no device tree\n");
		return;
	}
	show(r2, "", "model");
	show(r2, "chosen", "bootargs");
	print("payload: done\n");
}
