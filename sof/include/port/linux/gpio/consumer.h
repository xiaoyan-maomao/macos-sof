#ifndef __PORT_LINUX_GPIO_CONSUMER_H__
#define __PORT_LINUX_GPIO_CONSUMER_H__
#include "../kernel.h"

/*
 * The real implementation lives in src/port/port_gpiolib.c: it resolves
 * con_ids through the driver's acpi_gpio_mapping and drives the INTC1055
 * (TGL-LP pinctrl) PADCFG registers directly.  The empty inline stubs that
 * used to live here were one of the reasons the speaker amplifier GPIO
 * (ESSX8336 GPP_D1, _CRS GpioIo #0) never toggled.
 */
struct gpio_desc;
enum gpiod_flags { GPIOD_ASIS = 0, GPIOD_IN, GPIOD_OUT_LOW, GPIOD_OUT_HIGH };

struct gpio_desc *devm_gpiod_get(struct device *dev, const char *con_id,
				 enum gpiod_flags flags);
struct gpio_desc *devm_gpiod_get_optional(struct device *dev,
					  const char *con_id,
					  enum gpiod_flags flags);
struct gpio_desc *gpiod_get_optional(struct device *dev, const char *con_id,
				     enum gpiod_flags flags);
void gpiod_set_value_cansleep(struct gpio_desc *g, int value);
void gpiod_set_value(struct gpio_desc *g, int value);
int gpiod_direction_output(struct gpio_desc *g, int value);
int gpiod_direction_input(struct gpio_desc *g);
void gpiod_set_consumer_name(struct gpio_desc *g, const char *name);
unsigned int gpiod_padcfg_raw(const struct gpio_desc *g);
void gpiod_lookup_stats(const struct gpio_desc *g, const char *tag);
int gpiod_get_value_cansleep(const struct gpio_desc *g);
void gpiod_put(struct gpio_desc *g);
#endif
