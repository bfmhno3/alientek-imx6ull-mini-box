/* GICv2 as integrated in the Cortex-A7 MPCore. See the GICv2 specification. */
#include <stddef.h>

#include "io.h"
#include "irq.h"

/* CBAR gives this on the chip, but QEMU reads it as 0. */
#define GIC_BASE 0x00A00000
#define GICD_BASE (GIC_BASE + 0x1000)
#define GICC_BASE (GIC_BASE + 0x2000)

#define GICD_CTLR REG32(GICD_BASE + 0x000)
#define GICD_TYPER REG32(GICD_BASE + 0x004)
#define GICD_IGROUPR(n) REG32(GICD_BASE + 0x080 + 4 * (n))
#define GICD_ISENABLER(n) REG32(GICD_BASE + 0x100 + 4 * (n))
#define GICD_ICENABLER(n) REG32(GICD_BASE + 0x180 + 4 * (n))
/* One byte per interrupt */
#define GICD_IPRIORITYR ((volatile uint8_t *)(GICD_BASE + 0x400))
#define GICD_ITARGETSR ((volatile uint8_t *)(GICD_BASE + 0x800))

#define GICC_CTLR REG32(GICC_BASE + 0x000)
#define GICC_PMR REG32(GICC_BASE + 0x004)
#define GICC_IAR REG32(GICC_BASE + 0x00C)
#define GICC_EOIR REG32(GICC_BASE + 0x010)

/* 32 private and 128 shared interrupts on the i.MX6ULL */
#define NR_IRQS 160

static void (*handlers[NR_IRQS])(void);

void gic_init(void)
{
	uint32_t words = (GICD_TYPER & 0x1f) + 1;

	for (uint32_t i = 0; i < words; i++) {
		GICD_ICENABLER(i) = 0xffffffff;
		GICD_IGROUPR(i) = 0; /* group 0 is delivered as IRQ */
	}

	GICC_PMR = 0xF8; /* let every priority through */
	GICC_CTLR = 1;
	GICD_CTLR = 1;
}

void gic_enable(uint32_t id, uint8_t priority, void (*handler)(void))
{
	if (id >= NR_IRQS)
		return;

	handlers[id] = handler;
	GICD_IPRIORITYR[id] = priority;
	GICD_ITARGETSR[id] = 1; /* CPU0; ignored for private interrupts */
	GICD_ISENABLER(id / 32) = 1u << (id % 32);
}

void irq_dispatch(void)
{
	uint32_t iar = GICC_IAR;
	uint32_t id = iar & 0x3ff;

	/* 1020 and above are special: there is nothing to acknowledge. */
	if (id >= 1020)
		return;

	if (id < NR_IRQS && handlers[id] != NULL)
		handlers[id]();

	GICC_EOIR = iar;
}
