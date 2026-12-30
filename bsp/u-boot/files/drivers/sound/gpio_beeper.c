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
	struct gpio_desc gpio;
};

static int gpio_beeper_start_beep(struct udevice *dev, int frequency_hz)
{
	struct gpio_beeper_priv *priv = dev_get_priv(dev);

	return dm_gpio_set_value(&priv->gpio, 1);
}

static int gpio_beeper_stop_beep(struct udevice *dev)
{
	struct gpio_beeper_priv *priv = dev_get_priv(dev);

	return dm_gpio_set_value(&priv->gpio, 0);
}

static int gpio_beeper_probe(struct udevice *dev)
{
	struct gpio_beeper_priv *priv = dev_get_priv(dev);

	return gpio_request_by_name(dev, "gpios", 0, &priv->gpio, GPIOD_IS_OUT);
}

static const struct sound_ops gpio_beeper_ops = {
    .start_beep = gpio_beeper_start_beep,
    .stop_beep = gpio_beeper_stop_beep,
};

static const struct udevice_id gpio_beeper_ids[] = {
    {.compatible = "gpio-beeper"}, {}};

U_BOOT_DRIVER(gpio_beeper) = {
    .name = "gpio_beeper",
    .id = UCLASS_SOUND,
    .of_match = gpio_beeper_ids,
    .ops = &gpio_beeper_ops,
    .probe = gpio_beeper_probe,
    .priv_auto = sizeof(struct gpio_beeper_priv),
};
