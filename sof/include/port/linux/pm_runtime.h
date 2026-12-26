#ifndef __PORT_LINUX_PM_RUNTIME_H__
#define __PORT_LINUX_PM_RUNTIME_H__
#include "kernel.h"
#include "pm.h"
#define pm_runtime_enable(d)		do { } while (0)
#define pm_runtime_allow(d)		do { } while (0)
#define pm_runtime_forbid(d)		do { } while (0)
#define pm_runtime_resume_and_get(d)	0
#define pm_runtime_active(d)		1
#define pm_runtime_disable(d)		do { } while (0)
#define pm_runtime_set_active(d)	do { } while (0)
#define pm_runtime_set_suspended(d)	do { } while (0)
#define pm_runtime_get_sync(d)		0
#define pm_runtime_put(d)		0
/*
 * pm_runtime_get_if_active：只在"已 active"时取引用并返回 1，
 * 否则 0（不 resume）。上游 6.14 是单参
 * （pm_runtime_get_if_active(struct device *dev)）。
 * 端口无 runtime PM：设备恒算 active，返回 1。
 * ⚠️ 注意：这会让 hdac_device.c 的 keep_power_up 走"已上电"分支，
 * 与端口 PM 空操作的既定语义一致。
 */
#define pm_runtime_get_if_active(d)	1
#define pm_runtime_put_autosuspend(d)	0
#define pm_runtime_put_noidle(d)	0
#define pm_runtime_get_noresume(d)	do { } while (0)
#define pm_runtime_mark_last_busy(d)	do { } while (0)
#define pm_runtime_use_autosuspend(d)	do { } while (0)
#define pm_runtime_set_autosuspend_delay(d, v) do { } while (0)
#define pm_runtime_suspended(d)		0
#endif
