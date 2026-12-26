/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef __PORT_LINUX_DEVICE_H__
#define __PORT_LINUX_DEVICE_H__
#include "kernel.h"
#include "sysfs.h"
/*
 * 上游 include/linux/device.h 会链式 include <linux/pm.h>（dev_pm_ops/
 * SYSTEM_SLEEP_PM_OPS 等）；max98390/max98927 等 codec 依赖该链。
 */
#include "pm.h"
#define DEVICE_NAME_SIZE	32
struct device_node;
struct device_driver;
struct bus_type;
struct device_class;
struct dev_pm_ops;
struct attribute_group;
struct kobj_uevent_env;
struct device_type {
	const char *name;
	const struct attribute_group **groups;
	int (*uevent)(struct device *dev, struct kobj_uevent_env *env);
	char *(*devnode)(struct device *dev, unsigned short *mode);
	void (*release)(struct device *dev);
	const struct dev_pm_ops *pm;
};
struct dev_pm_ops;
struct attribute_group;
struct module;
struct device;
/* device_add/del/is_registered 的真实定义在 src/port/port_asoc_stubs.c
 * （macOS 设备模型边界）。这里必须是非 static 的普通声明——早先写成
 * "static inline" 前申明会让每个调用 TU 拿到一个未定义的静态副本，
 * .c 里的定义反而链接不进来。 */
int device_add(struct device *d);
void device_del(struct device *d);
int device_is_registered(struct device *d);
static inline void device_initialize(struct device *d);
static inline void device_enable_async_suspend(struct device *d);
struct device {
	void		*os_device;
	void		*driver_data;
	const char	*init_name;
	struct device	*parent;
	u64		coherent_dma_mask;
	u64		dma_mask;
	void		*devres;
	void		*platform_data;
	struct device_node *of_node;
	struct device_driver *driver;
	struct bus_type	*bus;
#ifdef __cplusplus
	struct device_class *dev_class;
#else
	struct device_class *class;
#endif
	const struct attribute_group **groups;
	struct device_type *type;
	unsigned int devt;
	void		(*release)(struct device *dev);
	const char	*kobj_name;
	/*
	 * 上游 struct device 内嵌 struct kobject kobj（sound/core/init.c 的
	 * kobject_set_name(&card->card_dev.kobj, ...) 与 sysfs 都要用）。
	 * 放最后：sysfs/device-id 等头只取地址，不依赖偏移。
	 */
	struct kobject	kobj;
	/*
	 * 端口私有"已登记"标记：macOS 没有设备模型，device_add/del 只在
	 * 端口语义里翻这个位（见 src/port/port_asoc_stubs.c 的实现），
	 * device_is_registered() 读它。上游那个真由总线模型维护。
	 */
	unsigned int	port_registered;
};
/* kobj_to_dev：kobject 指针反查宿主 device（上游语义）。必须在
 * struct device 完整之后定义（container_of 用 offsetof）。 */
static inline struct device *kobj_to_dev(struct kobject *k)
{
	return k ? container_of(k, struct device, kobj) : NULL;
}
/* 上游 include/linux/device.h 的 probe 类型（驱动可请求异步 probe） */
enum probe_type {
	PROBE_DEFAULT_STRATEGY,
	PROBE_PREFER_ASYNCHRONOUS,
	PROBE_FORCE_SYNCHRONOUS,
};

struct device_driver {
	const char *name;
	struct bus_type *bus;
	int (*probe)(struct device *dev);
	int (*remove)(struct device *dev);
	void (*shutdown)(struct device *dev);
	enum probe_type probe_type;
	const struct of_device_id *of_match_table;
	const struct acpi_device_id *acpi_match_table;
	struct module *owner;
	const struct dev_pm_ops *pm;
};
static inline void device_initialize(struct device *d) { (void)d; }
static inline void device_enable_async_suspend(struct device *d) { (void)d; }
static inline int driver_register(struct device_driver *d) { (void)d; return 0; }
static inline void driver_unregister(struct device_driver *d) { (void)d; }
static inline void *dev_get_drvdata(const struct device *dev) { return dev ? dev->driver_data : NULL; }
static inline void dev_set_drvdata(struct device *dev, void *data) { if (dev) dev->driver_data = data; }
static inline void *dev_get_platdata(const struct device *d) { return d ? d->platform_data : NULL; }
static inline void dev_set_platdata(struct device *d, void *p) { if (d) d->platform_data = p; }
static inline const char *dev_name(const struct device *dev) { return (dev && dev->init_name) ? dev->init_name : "sof"; }
#define device_lock(d)		do { } while (0)
#define device_unlock(d)	do { } while (0)
static inline int device_add_groups(struct device *d, const struct attribute_group **g) { (void)d; (void)g; return 0; }
static inline void device_remove_groups(struct device *d, const struct attribute_group **g) { (void)d; (void)g; }
static inline void dev_set_name(struct device *d, const char *fmt, ...) { (void)d; (void)fmt; }
static inline int device_register(struct device *d) { (void)d; return 0; }
static inline void device_unregister(struct device *d) { (void)d; }
struct devres;
void *devres_alloc(void (*release)(struct device *, void *), size_t size, gfp_t flags);
int devres_destroy(struct device *dev, void (*release)(struct device *, void *), void *match, void *data);
void devres_free(void *res);
void devres_add(struct device *dev, void *res);
void *devres_remove(struct device *dev, void (*release)(struct device *, void *));
int devres_for_each_res(struct device *dev, void (*release)(struct device *, void *), void *data);
/*
 * devres_find：端口 devres 策略是"只分配不登记"（devres_add 空操作，
 * 见 src/port/port_asoc_stubs.c），因此永远找不到东西。
 * ⚠️ 注意：sound/core/init.c 的错误路径靠它回收半成品 card，端口上
 * 该路径会漏这半块内存——只有 snd_card_new 中途失败（极少数分配失败）
 * 才会走到，属已知代价。
 */
static inline void *devres_find(struct device *dev,
				void (*release)(struct device *, void *),
				void *match, void *match_data)
{ (void)dev; (void)release; (void)match; (void)match_data; return NULL; }
static inline const char *dev_driver_string(struct device *dev)
{
	if (!dev)
		return "none";
	if (dev->driver && dev->driver->name)
		return dev->driver->name;
	if (dev->kobj_name)
		return dev->kobj_name;
	return "none";
}
#define get_device(d)		((struct device *)(d))
#define put_device(d)		do { } while (0)
struct device_link { int dummy; };
/* 上游 struct bus_type 摘录：hda_bus_type.c 用 .name/.match/.uevent 初始化，
 * probe/remove/pm 字段保留以兼容其他上游驱动。 */
struct kobj_uevent_env { int dummy; };
struct bus_type {
	const char *name;
	int (*match)(struct device *dev, const struct device_driver *drv);
	int (*uevent)(const struct device *dev, struct kobj_uevent_env *env);
	int (*probe)(struct device *dev);
	void (*sync_state)(struct device *dev);
	void (*remove)(struct device *dev);
	void (*shutdown)(struct device *dev);
	int (*online)(struct device *dev);
	int (*offline)(struct device *dev);
	const struct dev_pm_ops *pm;
	const struct attribute_group **bus_groups;
	const struct attribute_group **dev_groups;
	const struct attribute_group **drv_groups;
};
/* macOS 无设备模型/总线：bus_register 恒成功（不实际产生匹配），
 * bus_unregister 无操作。⚠️ 调用方把返回值当错误码判。 */
static inline int bus_register(struct bus_type *b) { (void)b; return 0; }
static inline void bus_unregister(struct bus_type *b) { (void)b; }
static inline int add_uevent_var(struct kobj_uevent_env *env, const char *fmt, ...)
{ (void)env; (void)fmt; return 0; }
#define subsys_initcall(fn)	/* macOS kext 无 initcall 机制 */
#define device_link_add(a, b, c)	((struct device_link *)NULL)
#define DL_FLAG_STATELESS		0
#define device_link_del(l)		do { } while (0)
#define devm_add_action_or_reset(d, f, x)	0
/*
 * devm_add_action：端口 devres 策略是"只分配不登记"（见
 * src/port/port_asoc_stubs.c 的 devres_add 空操作），这里同样恒 0。
 * ⚠️ 注意：注册的 action 不会在设备释放时回调（init.c 的
 * trigger_card_free 不会被 devm 触发）；card 释放路径在端口由
 * port_snd_card_free 显式管理，属已知降级。
 */
#define devm_add_action(dev, action, data)	(0)
#define devm_remove_action(d, f, x)		do { } while (0)

/* --------------------------------------------------------------- class 面 */
/*
 * struct class 与上游 device/class.h 对齐（sound/sound_core.c 的
 * sound_class 只用到 name/devnode 两个字段）。macOS 无设备类概念，
 * class_register/unregister 只做"登记标记"式 no-op，恒 0 成功。
 * ⚠️ 注意：这不会真正创建 /sys/class/sound 或任何节点——user space
 * 设备访问在 macOS 上由 IOAudio 家族替代。
 *
 * ⚠️ class 在 C++ 是关键字：struct class 只有 C 能写。C++ TU
 * （src/port/*.cpp 经 pci.h→device.h 进来）不需要这些符号，整体
 * 用 __cplusplus 挡住，别把 sound_core.c 的 API 面泄进 C++。
 */
#ifndef __cplusplus
struct class {
	const char		*name;
	const struct attribute_group	**class_groups;
	const struct attribute_group	**dev_groups;
	int (*dev_uevent)(const struct device *dev, struct kobj_uevent_env *env);
	char *(*devnode)(const struct device *dev, umode_t *mode);
	void (*class_release)(const struct class *class);
	void (*dev_release)(struct device *dev);
	int (*shutdown_pre)(struct device *dev);
};

static inline int class_register(const struct class *cls)
{
	/* 无类可注册：恒成功，让 sound_core/init.c 的 init 链走下去 */
	(void)cls;
	return 0;
}

static inline void class_unregister(const struct class *cls) { (void)cls; }

/* 上游 device_create/device_destroy：macOS 无 /dev 节点，no-op 返回 0/NULL */
static inline struct device *device_create(const struct class *cls,
					   struct device *parent,
					   unsigned int devt,
					   void *drvdata,
					   const char *fmt, ...)
{
	(void)cls; (void)parent; (void)devt; (void)drvdata; (void)fmt;
	return NULL;
}

static inline void device_destroy(const struct class *cls, unsigned int devt)
{
	(void)cls; (void)devt;
}
#endif /* !__cplusplus */

#endif