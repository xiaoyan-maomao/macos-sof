#ifndef __PORT_LINUX_GPIO_MACHINE_H__
#define __PORT_LINUX_GPIO_MACHINE_H__
#include "../kernel.h"
/*
 * devm 版本必须转发到 port_gpiolib 的真实注册（acpi_dev_add_driver_gpios
 * 把 mapping 存进 g_gpio_mapping，gpiod_get_* 靠它匹配 con_id）。
 * 此前是丢弃 g 的空桩：lookup 永远拒绝，gpio_speakers 为 NULL，
 * 功放使能序列从未执行 —— 扬声器无声的直接根因。
 * ⚠️ 空指针/野指针风险：d 为 NULL 时上游语义也允许（仅记录归属），
 * 真实校验在 acpi_dev_add_driver_gpios/lookup 内。
 */
struct acpi_device;
struct acpi_gpio_mapping;
int acpi_dev_add_driver_gpios(struct acpi_device *adev, const struct acpi_gpio_mapping *map);
static inline int devm_acpi_dev_add_driver_gpios(struct device *d, const void *g)
{
	(void)d;
	return acpi_dev_add_driver_gpios(NULL, (const struct acpi_gpio_mapping *)g);
}
struct gpiod_lookup { const char *key; const char *chip_label; unsigned int chip_hwnum; unsigned int idx; unsigned long flags; };
struct gpiod_lookup_table { struct list_head list; const char *dev_id; struct gpiod_lookup table[]; };
static inline void gpiod_add_lookup_table(struct gpiod_lookup_table *t) { (void)t; }
static inline void gpiod_remove_lookup_table(struct gpiod_lookup_table *t) { (void)t; }
#endif
