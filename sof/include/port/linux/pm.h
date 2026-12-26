/* SPDX-License-Identifier: BSD-3-Clause */
/* Linux device power-management shim: enough for the PCI driver tables. */
#ifndef __PORT_LINUX_PM_H__
#define __PORT_LINUX_PM_H__

#include "kernel.h"

struct device;

struct dev_pm_ops {
	int (*prepare)(struct device *dev);
	void (*complete)(struct device *dev);
	int (*suspend)(struct device *dev);
	int (*resume)(struct device *dev);
	int (*freeze)(struct device *dev);
	int (*thaw)(struct device *dev);
	int (*poweroff)(struct device *dev);
	int (*restore)(struct device *dev);
	int (*suspend_late)(struct device *dev);
	int (*resume_early)(struct device *dev);
	int (*freeze_late)(struct device *dev);
	int (*thaw_early)(struct device *dev);
	int (*poweroff_late)(struct device *dev);
	int (*restore_early)(struct device *dev);
	int (*suspend_noirq)(struct device *dev);
	int (*resume_noirq)(struct device *dev);
	int (*freeze_noirq)(struct device *dev);
	int (*thaw_noirq)(struct device *dev);
	int (*poweroff_noirq)(struct device *dev);
	int (*restore_noirq)(struct device *dev);
	int (*runtime_suspend)(struct device *dev);
	int (*runtime_resume)(struct device *dev);
	int (*runtime_idle)(struct device *dev);
};

#define SYSTEM_SLEEP_PM_OPS(suspend_fn, resume_fn)			\
	.suspend = suspend_fn,						\
	.resume = resume_fn,						\
	.freeze = suspend_fn,						\
	.thaw = resume_fn,						\
	.poweroff = suspend_fn,						\
	.restore = resume_fn,

#define RUNTIME_PM_OPS(suspend_fn, resume_fn, idle_fn)			\
	.runtime_suspend = suspend_fn,					\
	.runtime_resume = resume_fn,					\
	.runtime_idle = idle_fn,

/* 上游 pm_ptr：无 CONFIG_PM 裁剪语义，本移植恒取地址 */
#define pm_ptr(_ptr)		(_ptr)
#define pm_sleep_ptr(_ptr)	(_ptr)

/*
 * TODO(未实现)：本移植层没有 runtime PM 生命周期（设备常驻 D0），
 * runtime resume 是 no-op。
 * ⚠️ 空指针/野指针风险：dev 由调用方保证（codec probe 路径的 &client->dev）。
 */
static inline int pm_runtime_resume(struct device *dev) { (void)dev; return 0; }
static inline int pm_runtime_get_sync(struct device *dev) { (void)dev; return 0; }
static inline void pm_runtime_put_noidle(struct device *dev) { (void)dev; }
static inline void pm_runtime_put_sync(struct device *dev) { (void)dev; }
static inline void pm_runtime_disable(struct device *dev) { (void)dev; }
static inline void pm_runtime_set_active(struct device *dev) { (void)dev; }
static inline void pm_runtime_enable(struct device *dev) { (void)dev; }
static inline void pm_runtime_dont_use_autosuspend(struct device *dev) { (void)dev; }
static inline void pm_runtime_set_autosuspend_delay(struct device *dev, int d) { (void)dev; (void)d; }
static inline void pm_runtime_use_autosuspend(struct device *dev) { (void)dev; }
static inline void pm_runtime_mark_last_busy(struct device *dev) { (void)dev; }
static inline int pm_runtime_put_autosuspend(struct device *dev) { (void)dev; return 0; }
static inline int pm_runtime_resume_and_get(struct device *dev) { (void)dev; return 0; }
static inline void pm_runtime_get_noresume(struct device *dev) { (void)dev; }

#endif
