/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * linux/sysfs.h shim。
 *
 * macOS 没有 sysfs：这里提供"可建树、可命名、可释放、但不可见"的最小
 * kobject 面——上游 hdac_sysfs.c / cs43130.c 等按 kobject 建 widget 目录
 * 树，端口侧只需要语义完整（引用计数、release、命名解析），不需要可见。
 */
#ifndef __PORT_LINUX_SYSFS_H__
#define __PORT_LINUX_SYSFS_H__
#include "kernel.h"
typedef unsigned short umode_t;
struct kobject;
struct kobj_type;
struct sysfs_ops;
struct attribute { const char *name; umode_t mode; };
struct attribute_group { const char *name; struct attribute **attrs; const struct attribute_group **groups; umode_t (*is_visible)(struct kobject *, struct attribute *, int); };
struct device_attribute { struct attribute attr; ssize_t (*show)(struct device *, struct device_attribute *, char *); ssize_t (*store)(struct device *, struct device_attribute *, const char *, size_t); };
#define DEVICE_ATTR_RO(_name) struct device_attribute dev_attr_##_name = { .attr = { .name = #_name, .mode = 0444 } }
#define DEVICE_ATTR_RW(_name) struct device_attribute dev_attr_##_name = { .attr = { .name = #_name, .mode = 0644 } }
#define __ATTR_RO(_name) { .attr = { .name = #_name, .mode = 0444 } }
#define __ATTR_RW(_name) { .attr = { .name = #_name, .mode = 0644 } }

/* ------------------------------------------------------------ kobject */
/* struct kref / kref_init / kref_put 复用 kernel.h 的定义（atomic_t 计数） */

struct kobject {
	const char		*name;
	struct kobject		*parent;
	const struct kobj_type	*ktype;
	struct kref		kref;
};

struct sysfs_ops {
	ssize_t (*show)(struct kobject *, struct attribute *, char *);
	ssize_t (*store)(struct kobject *, struct attribute *, const char *, size_t);
};

struct kobj_type {
	void (*release)(struct kobject *kobj);
	const struct sysfs_ops *sysfs_ops;
	struct attribute **default_attrs;
};

/* uevent 类型：上游 enum uevent_action；macOS 无 uevent，取任意非零值 */
#define KOBJ_ADD		0
#define KOBJ_REMOVE		1
#define KOBJ_CHANGE		2

/* kobj_to_dev 的真实实现 moved to linux/device.h（那里 struct device
 * 才完整，container_of 的 offsetof 才可用）。 */

/*
 * kobject_set_name：vsnprintf 到每个 TU 私有的静态缓冲。
 * ⚠️ 同名调用互相覆盖（kobject 名字仅用于诊断与 nid 解析，端口侧
 * widget 树名字各不相同由 kobject_add 逐对象 kstrdup，不经过这里）。
 */
static inline int kobject_set_name(struct kobject *kobj, const char *fmt, ...)
{
	static char s_kobj_name[64];

	if (!kobj || !fmt)
		return -EINVAL;
	va_list ap;

	va_start(ap, fmt);
	int r = vsnprintf(s_kobj_name, sizeof(s_kobj_name), fmt, ap);
	va_end(ap);
	if (r < 0)
		return r;
	kobj->name = s_kobj_name;
	return 0;
}

static inline int kobject_init(struct kobject *kobj, const struct kobj_type *ktype)
{
	if (!kobj || !ktype)
		return -EINVAL;
	kobj->ktype = ktype;
	atomic_set(&kobj->kref.refcount, 1);
	return 0;
}

/*
 * kobject_add：为名字做 kstrdup（各自独立存储，get_codec_nid 要解析），
 * 复用 port_kstrdup（kernel.h 已有）。无 sysfs 目录可挂，记 parent 即可。
 */
static inline int kobject_add(struct kobject *kobj, struct kobject *parent,
			      const char *fmt, ...)
{
	char buf[48];

	if (!kobj || !parent || !fmt)
		return -EINVAL;
	va_list ap;

	va_start(ap, fmt);
	int r = vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (r < 0)
		return r;
	if (r >= (int)sizeof(buf))
		r = sizeof(buf) - 1;
	kobj->name = kstrdup(buf, GFP_KERNEL);
	if (!kobj->name) {
		/* kstrdup 失败：不要留下半成品对象 */
		return -ENOMEM;
	}
	kobj->parent = parent;
	return 0;
}

/*
 * kobject_put：按上游语义，最后一个引用释放时调用 ktype->release()
 * （release 负责 kfree(kobj) 本身，如 hdac_sysfs.c 的 widget_release），
 * 名字副本由这里统一 kfree，避免 double free。
 */
static inline void kobject_put(struct kobject *kobj)
{
	int rc;

	if (!kobj || !kobj->ktype)
		return;
	/* port atomic_dec 是 void：先读再写回（端口 IOKit 侧串行执行，
	 * 无并发 put 竞争；语义与上游 kref_put 一致）。 */
	rc = atomic_read(&kobj->kref.refcount);
	atomic_set(&kobj->kref.refcount, rc - 1);
	if (rc - 1 != 0)
		return;
	if (kobj->ktype->release)
		kobj->ktype->release(kobj);
	kfree((void *)kobj->name);
	kobj->name = NULL;
}

static inline struct kobject *kobject_create_and_add(const char *name,
						     struct kobject *parent)
{
	struct kobject *kobj;

	if (!name || !parent)
		return NULL;
	kobj = (struct kobject *)kzalloc(sizeof(*kobj), GFP_KERNEL);
	if (!kobj)
		return NULL;
	kobj->name = kstrdup(name, GFP_KERNEL);
	if (!kobj->name) {
		kfree(kobj);
		return NULL;
	}
	kobj->parent = parent;
	atomic_set(&kobj->kref.refcount, 1);
	return kobj;
}

/* macOS 无 uevent 总线，静默成功即可（调用方只判返回值 < 0 报错） */
static inline int kobject_uevent(struct kobject *kobj, int type)
{
	(void)kobj;
	(void)type;
	return 0;
}

static inline int kstrtoint(const char *s, unsigned int base, int *res)
{
	char *end = NULL;
	long v;

	if (!s || !res)
		return -EINVAL;
	v = strtol(s, &end, base);
	if (end == s)
		return -EINVAL;
	*res = (int)v;
	return 0;
}

/* ------------------------------------------------------------ group 面 */
/* 注意：必须留在 guard 内。曾经放在 #endif 之后，同一 TU 经
 * device.h 与直接 include 两条路径进来时构成重复定义。
 * 形参用 void*：上游 device 系与 kobject 系都调这几个函数。 */
static inline int device_create_file(struct device *d, const struct device_attribute *a) { (void)d; (void)a; return 0; }
static inline void device_remove_file(struct device *d, const struct device_attribute *a) { (void)d; (void)a; }
static inline int sysfs_emit(char *buf, const char *fmt, ...) { if (buf) buf[0] = 0; return 0; }
static inline int sysfs_emit_at(char *buf, int at, const char *fmt, ...) { (void)buf; (void)at; return 0; }
static inline int sysfs_create_group(void *o, const struct attribute_group *g) { (void)o; (void)g; return 0; }
static inline void sysfs_remove_group(void *o, const struct attribute_group *g) { (void)o; (void)g; }
static inline int sysfs_create_groups(void *o, const struct attribute_group **g) { (void)o; (void)g; return 0; }
static inline void sysfs_remove_groups(void *o, const struct attribute_group **g) { (void)o; (void)g; }
#endif