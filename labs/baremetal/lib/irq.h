/* Exceptions and the GICv2 interrupt controller. */
#ifndef IRQ_H
#define IRQ_H

#include <stdint.h>

/* Set VBAR and the IRQ, ABT and UND stacks. */
void exceptions_init(void);

void gic_init(void);
/* A lower priority value is more urgent. */
void gic_enable(uint32_t id, uint8_t priority, void (*handler)(void));
/* Called from vectors.S. */
void irq_dispatch(void);

static inline void irq_enable(void)
{
	__asm__ volatile("cpsie i" ::: "memory");
}

static inline void irq_disable(void)
{
	__asm__ volatile("cpsid i" ::: "memory");
}

#endif
