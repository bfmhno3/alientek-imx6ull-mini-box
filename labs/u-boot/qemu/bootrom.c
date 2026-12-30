/*
 * A stand-in for the i.MX6ULL boot ROM in QEMU: read the image at offset 1 KiB
 * of the microSD card, run its DCD and jump to it, as described in chapter 8 of
 * the reference manual. The real ROM prints nothing; this one says why it gave
 * up.
 */
#include <stdbool.h>
#include <stdint.h>

#include "clock.h"
#include "io.h"
#include "printf.h"
#include "sd.h"
#include "timer.h"
#include "uart.h"

/* QEMU leaves this 0, and U-Boot waits for it. */
#define PMU_MISC0_SET REG32(0x020C8154)
#define MISC0_REFTOP_VBGUP (1u << 7)
/* Boot device for U-Boot's SPL, instead of the switches in SRC_SBMR1 */
#define SRC_GPR9 REG32(0x020D8040)
#define SRC_GPR10 REG32(0x020D8044)
#define BOOT_CFG_SD 0x40u
#define GPR10_BOOT_FROM_GPR9 (1u << 28)

#define IMAGE_SECTOR 2
#define IMAGE_OFFSET 0x400u
#define HEADER_SECTORS 6
#define IVT_HEADER 0x402000D1u
#define IVT_HEADER_MASK 0xF0FFFFFFu
#define DCD_TAG 0xD2
#define DCD_WRITE 0xCC

/* The OCRAM that the real ROM leaves to the image */
#define OCRAM_START 0x00900000u
#define OCRAM_END 0x00920000u
#define OCRAM_FREE_START 0x00907000u
#define OCRAM_FREE_END 0x00918000u

struct ivt {
	uint32_t header, entry, reserved1, dcd, boot_data, self, csf, reserved2;
};

struct boot_data {
	uint32_t start, length, plugin;
};

static uint32_t header[HEADER_SECTORS * SD_BLOCK_SIZE / 4];

static __attribute__((noreturn)) void give_up(const char *why)
{
	printf("bootrom: %s\n", why);
	uart_flush();
	for (;;)
		__asm__ volatile("wfe");
}

static uint32_t be16(const uint8_t *p)
{
	return p[0] << 8 | p[1];
}

static uint32_t be32(const uint8_t *p)
{
	return be16(p) << 16 | be16(p + 2);
}

static void run_dcd(const uint8_t *dcd)
{
	const uint8_t *end = dcd + be16(dcd + 1);

	if (dcd[0] != DCD_TAG)
		give_up("bad DCD");
	for (const uint8_t *cmd = dcd + 4; cmd < end; cmd += be16(cmd + 1)) {
		/* Plain 32-bit writes are all that mkimage emits here. */
		if (cmd[0] != DCD_WRITE || cmd[3] != 4)
			give_up("unsupported DCD command");
		for (const uint8_t *p = cmd + 4; p < cmd + be16(cmd + 1);
		     p += 8)
			REG32(be32(p)) = be32(p + 4);
	}
}

int main(void)
{
	const struct ivt *ivt = (const struct ivt *)header;
	const struct boot_data *data;
	uint32_t first, sectors;

	clock_init();
	uart_init();
	timer_init();
	PMU_MISC0_SET = MISC0_REFTOP_VBGUP;
	SRC_GPR9 = BOOT_CFG_SD;
	SRC_GPR10 = GPR10_BOOT_FROM_GPR9;

	if (sd_init() || sd_read(IMAGE_SECTOR, HEADER_SECTORS, header))
		give_up("no card");
	if ((ivt->header & IVT_HEADER_MASK) != (IVT_HEADER & IVT_HEADER_MASK))
		give_up("no image on the card");
	data = (const void *)((uint32_t)header + ivt->boot_data - ivt->self);
	if (ivt->dcd)
		run_dcd((const uint8_t *)header + ivt->dcd - ivt->self);

	first = data->start;
	if (first >= OCRAM_START && first < OCRAM_END &&
	    (first < OCRAM_FREE_START || first + data->length > OCRAM_FREE_END))
		give_up("the image overlaps memory the boot ROM uses");

	/* The image starts at the beginning of the card, not at the IVT. */
	sectors = (data->length + SD_BLOCK_SIZE - 1) / SD_BLOCK_SIZE;
	if (sd_read(IMAGE_SECTOR, sectors - IMAGE_SECTOR,
		    (void *)(first + IMAGE_OFFSET)))
		give_up("cannot read the image");
	uart_flush();
	((void (*)(void))ivt->entry)();
	return 0;
}
