#ifndef __PORT_LINUX_PLATFORM_DEVICE_H__
#define __PORT_LINUX_PLATFORM_DEVICE_H__
#include "kernel.h"
#include "device.h"
#include "mod_devicetable.h"
#include "property.h"
/* struct resource 的唯一定义在 linux/ioport.h（与上游同），这里不再重复 */
#include "ioport.h"
struct platform_device {
	const char *name;
	int id;
	bool id_auto;
	struct device dev;
	const struct platform_device_id *id_entry;
	u32 num_resources;
	struct resource *resource;
};
struct platform_driver {
	int (*probe)(struct platform_device *);
	void (*remove)(struct platform_device *);
	struct device_driver driver;
	const struct platform_device_id *id_table;
};
#define PLATFORM_DEVID_NONE	(-1)
#define PLATFORM_DEVID_AUTO	(-2)
#define to_platform_device(d) container_of(d, struct platform_device, dev)
int platform_driver_register(struct platform_driver *d);
void platform_driver_unregister(struct platform_driver *d);
static inline struct platform_device *platform_device_alloc(const char *n, int id) { (void)n; (void)id; return NULL; }
static inline int platform_device_add(struct platform_device *p) { (void)p; return 0; }
static inline void platform_device_put(struct platform_device *p) { (void)p; }
static inline void platform_device_unregister(struct platform_device *p) { (void)p; }
struct platform_device *platform_device_register_data(struct device *parent,
	const char *name, int id, const void *data, size_t size);
static inline int platform_get_irq(struct platform_device *p, unsigned int n) { (void)p; (void)n; return -ENODEV; }
static inline int platform_get_irq_byname(struct platform_device *p, const char *n) { (void)p; (void)n; return -ENODEV; }
static inline int platform_get_irq_optional(struct platform_device *p, unsigned int n) { (void)p; (void)n; return -ENODEV; }
static inline void *platform_get_drvdata(const struct platform_device *p) { return p ? p->dev.driver_data : NULL; }
static inline void platform_set_drvdata(struct platform_device *p, void *d) { if (p) p->dev.driver_data = d; }
static inline void *devm_platform_ioremap_resource(struct platform_device *p, unsigned int i) { (void)p; (void)i; return NULL; }
static inline void *devm_platform_ioremap_resource_byname(struct platform_device *p, const char *n) { (void)p; (void)n; return NULL; }
static inline struct platform_device *platform_device_register_simple(const char *n, int id, void *res, unsigned int num)
{
	/*
	 * res/num 是 struct resource 数组；port 的 platform 模型没有资源树
	 * （platform_get_irq 等本来就是空桩），只用 name/id 建 device，由
	 * platform_device_register_data 完成与 driver 的匹配/probe。
	 * 以前这里是 `return 0` 的空桩——snd_soc_util_init 的 "snd-soc-dummy"
	 * device 从未创建，soc_dummy_driver 注册后没有 device 可配、
	 * snd_soc_dummy_probe 从未跑，snd-soc-dummy component 从未注册 →
	 * tplg link "DMIC" 的 sanity check 报
	 * "Component snd-soc-dummy not found for link DMIC" → -EPROBE_DEFER。
	 */
	(void)res;
	(void)num;
	return platform_device_register_data(NULL, n, id, NULL, 0);
}
#endif
