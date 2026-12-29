/* GICv2 as integrated in the Cortex-A7 MPCore. See the GICv2 specification. */
#include <stddef.h>

#include "io.h"
#include "irq.h"

/* TODO(lab): define the distributor and CPU interface registers you need */

/* 32 private and 128 shared interrupts on the i.MX6ULL */
#define NR_IRQS 160

static void (*handlers[NR_IRQS])(void);

void gic_init(void)
{
	/* TODO(lab): disable everything, then enable the GIC */
}

void gic_enable(uint32_t id, uint8_t priority, void (*handler)(void))
{
	if (id >= NR_IRQS)
		return;

	handlers[id] = handler;
	/* TODO(lab): set priority and target, then enable the interrupt */
	(void)priority;
}

void irq_dispatch(void)
{
	/* TODO(lab): acknowledge, call the handler, signal the end */
	(void)handlers;
}
