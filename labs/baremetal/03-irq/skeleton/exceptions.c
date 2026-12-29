/* Exception setup and the handlers that report a crash. */
#include <stdint.h>

#include "io.h"
#include "irq.h"
#include "printf.h"

#define MODE_IRQ 0x12
#define MODE_SVC 0x13
#define MODE_ABT 0x17
#define MODE_UND 0x1b

extern uint32_t vectors[];

static uint8_t irq_stack[4096] __attribute__((aligned(8)));
static uint8_t abt_stack[1024] __attribute__((aligned(8)));
static uint8_t und_stack[1024] __attribute__((aligned(8)));

void exceptions_init(void)
{
	/* TODO(lab): point VBAR at vectors */
	/* TODO(lab): give IRQ, ABT and UND mode their stacks, stay in SVC */
	(void)vectors;
	(void)irq_stack;
	(void)abt_stack;
	(void)und_stack;
}

static void __attribute__((noreturn)) halt(void)
{
	for (;;)
		__asm__ volatile("wfe");
}

void undefined_handler(uint32_t pc)
{
	printf("undefined instruction at %p\n", (void *)pc);
	halt();
}

void prefetch_abort_handler(uint32_t pc)
{
	uint32_t ifsr, ifar;

	__asm__ volatile("mrc p15, 0, %0, c5, c0, 1" : "=r"(ifsr));
	__asm__ volatile("mrc p15, 0, %0, c6, c0, 2" : "=r"(ifar));
	printf("prefetch abort at %p ifsr 0x%lx ifar %p\n", (void *)pc, ifsr,
	       (void *)ifar);
	halt();
}

void data_abort_handler(uint32_t pc)
{
	uint32_t dfsr, dfar;

	__asm__ volatile("mrc p15, 0, %0, c5, c0, 0" : "=r"(dfsr));
	__asm__ volatile("mrc p15, 0, %0, c6, c0, 0" : "=r"(dfar));
	printf("data abort at %p dfsr 0x%lx dfar %p\n", (void *)pc, dfsr,
	       (void *)dfar);
	halt();
}
