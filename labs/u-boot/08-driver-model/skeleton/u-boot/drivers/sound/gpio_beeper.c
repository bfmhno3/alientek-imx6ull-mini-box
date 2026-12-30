// SPDX-License-Identifier: GPL-2.0+
/*
 * A beeper with its own oscillator, switched by a GPIO: it has one pitch, so
 * the requested frequency is ignored. Same binding as Linux
 * drivers/input/misc/gpio-beeper.c.
 */
#include <asm/gpio.h>
#include <dm.h>
#include <sound.h>

struct gpio_beeper_priv {
	/* TODO(lab): what the driver keeps per device. */
};

static int gpio_beeper_start_beep(struct udevice *dev, int frequency_hz)
{
	/* TODO(lab): sound the beeper. */
	return -ENOSYS;
}

static int gpio_beeper_stop_beep(struct udevice *dev)
{
	/* TODO(lab): silence it. */
	return -ENOSYS;
}

static int gpio_beeper_probe(struct udevice *dev)
{
	/* TODO(lab): get the GPIO from the device tree, silent. */
	return -ENOSYS;
}

static const struct sound_ops gpio_beeper_ops = {
    .start_beep = gpio_beeper_start_beep,
    .stop_beep = gpio_beeper_stop_beep,
};

static const struct udevice_id gpio_beeper_ids[] = {
    /* TODO(lab): which nodes does this driver handle? */
    {}};

U_BOOT_DRIVER(gpio_beeper) = {
    .name = "gpio_beeper",
    .id = UCLASS_SOUND,
    .of_match = gpio_beeper_ids,
    .ops = &gpio_beeper_ops,
    .probe = gpio_beeper_probe,
    /* TODO(lab): allocate the private data. */
};
