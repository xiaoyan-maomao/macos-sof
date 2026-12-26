#ifndef __PORT_LINUX_SUSPEND_H__
#define __PORT_LINUX_SUSPEND_H__
#include "kernel.h"
struct platform_suspend_ops;
static inline int suspend_set_ops(const struct platform_suspend_ops *ops) { (void)ops; return 0; }
static inline int register_pm_notifier(struct notifier_block *nb) { (void)nb; return 0; }
static inline int unregister_pm_notifier(struct notifier_block *nb) { (void)nb; return 0; }
#endif
