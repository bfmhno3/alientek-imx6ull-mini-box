/* Report whether the loader handed over the way the kernel expects. */
#include <stdbool.h>
#include <stdint.h>

#include "boot.h"
#include "uart.h"

#define PATTERN_WORDS 0x60000
#define DTB_SIZE 5000

extern const uint32_t pattern[PATTERN_WORDS];

/* The loader has set up UART1; only uart_putc() is used. */
static void print(const char *s)
{
	while (*s)
		uart_putc(*s++);
}

static void verdict(const char *name, bool good)
{
	print("payload: ");
	print(name);
	print(good ? " ok\n" : " bad\n");
}

static bool device_tree_complete(void)
{
	const volatile uint8_t *dtb = (const volatile uint8_t *)BOOT_DTB_ADDR;
	const volatile uint32_t *word =
	    (const volatile uint32_t *)BOOT_DTB_ADDR;

	/* Both words are big-endian. */
	return __builtin_bswap32(word[0]) == 0xd00dfeed &&
	       __builtin_bswap32(word[1]) == DTB_SIZE &&
	       dtb[DTB_SIZE - 1] == 0x5a;
}

static bool image_complete(void)
{
	for (uint32_t i = 0; i < PATTERN_WORDS; i++)
		if (pattern[i] != i * 0x9e3779b1u)
			return false;

	return true;
}

void payload_main(uint32_t r0, uint32_t r1, uint32_t r2, uint32_t cpsr,
		  uint32_t sctlr)
{
	(void)r1;

	verdict("r0", r0 == 0);
	verdict("r2", r2 == BOOT_DTB_ADDR);
	verdict("dtb", device_tree_complete());
	verdict("mode", (cpsr & 0x1f) == 0x13);
	verdict("irq", (cpsr & 0xc0) == 0xc0);
	verdict("mmu", !(sctlr & (1u << 0)));
	verdict("dcache", !(sctlr & (1u << 2)));
	verdict("image", image_complete());
}
