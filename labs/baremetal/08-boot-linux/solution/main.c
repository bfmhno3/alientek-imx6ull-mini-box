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

#define REG16(addr) (*(volatile uint16_t *)(addr))

/* Power-down counter enable of the three watchdogs (WMCR) */
#define WDOG1_WMCR REG16(0x020BC008)
#define WDOG2_WMCR REG16(0x020C0008)
#define WDOG3_WMCR REG16(0x021E4008)

#define EPIT1_CR REG32(0x020D0000)
#define GPT1_CR REG32(0x02098000)

#define FDT_MAGIC 0xd00dfeed
#define ZIMAGE_MAGIC 0x016f2818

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
	/* The header is big-endian: magic, then the total size. */
	if (__builtin_bswap32(header[0]) != FDT_MAGIC)
		return 0;

	return __builtin_bswap32(header[1]);
}

/* Size of the zImage that starts in this sector, 0 if it is none. */
static uint32_t zimage_size(const uint32_t *header)
{
	if (header[0x24 / 4] != ZIMAGE_MAGIC)
		return 0;

	/* The end and start addresses of the image */
	return header[0x2c / 4] - header[0x28 / 4];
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
	read_card(lba, (size + SD_BLOCK_SIZE - 1) / SD_BLOCK_SIZE, addr);
	printf("%s: %lu bytes at %p\n", name, size, (void *)addr);
}

/* Leave nothing running that could disturb the kernel. */
static void shut_down(void)
{
	/*
	 * The watchdogs' power-down counters start at reset and would fire
	 * after 16 seconds; U-Boot turns them off too.
	 */
	WDOG1_WMCR = 0;
	WDOG2_WMCR = 0;
	WDOG3_WMCR = 0;

	EPIT1_CR = 0;
	GPT1_CR &= ~1u;

	irq_disable();
	uart_flush();
	/* Also writes the loaded images from the D-cache back to DDR. */
	mmu_disable();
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
