/* Load a device tree and a zImage from the card and start the kernel. */
#include <stdint.h>

#include "boot.h"
#include "clock.h"
#include "io.h"
#include "irq.h"
#include "mmu.h"
#include "printf.h"
#include "sd.h"
#include "timer.h"
#include "uart.h"

/* TODO(lab): define the registers and magic numbers you need */

void enter_kernel(uint32_t zero, uint32_t machine, uint32_t dtb,
		  uint32_t entry);

static __attribute__((noreturn)) void halt(void)
{
	uart_flush();
	for (;;)
		__asm__ volatile("wfe");
}

/* Size of the device tree that starts in this sector, 0 if it is none. */
static uint32_t dtb_size(const uint32_t *header)
{
	/* TODO(lab): check the magic number and return the total size */
	(void)header;
	return 0;
}

/* Size of the zImage that starts in this sector, 0 if it is none. */
static uint32_t zimage_size(const uint32_t *header)
{
	/* TODO(lab): check the magic number and return the image size */
	(void)header;
	return 0;
}

static void read_card(uint32_t lba, uint32_t count, uint32_t addr)
{
	int err = sd_read(lba, count, (void *)addr);

	if (err) {
		printf("sd: error %d\n", err);
		halt();
	}
}

/*
 * Read the first sector at lba, learn the size from it and read the rest. Halt
 * if there is no such thing there or it is larger than max.
 */
static void load(const char *name, uint32_t lba, uint32_t addr, uint32_t max,
		 uint32_t (*size_of)(const uint32_t *))
{
	uint32_t size;

	read_card(lba, 1, addr);
	size = size_of((const uint32_t *)addr);
	if (size == 0 || size > max) {
		printf("no %s\n", name);
		halt();
	}
	/* TODO(lab): read all of it */
	printf("%s: %lu bytes at %p\n", name, size, (void *)addr);
}

/* Leave nothing running that could disturb the kernel. */
static void shut_down(void)
{
	/*
	 * TODO(lab): watchdogs, timers, interrupts, the UART, the MMU and the
	 * caches: what must happen before the jump, and in which order?
	 */
}

int main(void)
{
	int err;

	clock_init();
	uart_init();
	exceptions_init();
	gic_init();
	timer_init();
	mmu_init();

	err = sd_init();
	if (err) {
		printf("sd: error %d\n", err);
		halt();
	}
	load("dtb", BOOT_DTB_SECTOR, BOOT_DTB_ADDR, BOOT_DTB_MAX, dtb_size);
	load("zImage", BOOT_ZIMAGE_SECTOR, BOOT_ZIMAGE_ADDR, BOOT_ZIMAGE_MAX,
	     zimage_size);

	printf("starting kernel\n");
	shut_down();
	/* The machine type is not used with a device tree. */
	enter_kernel(0, 0xffffffff, BOOT_DTB_ADDR, BOOT_ZIMAGE_ADDR);
	return 0;
}
