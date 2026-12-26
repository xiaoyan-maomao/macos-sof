/* SPDX-License-Identifier: BSD-3-Clause */
/* Linux API shim: everything lives in kernel.h for this port. */
#ifndef __PORT_LINUX_MODULE_H__
#define __PORT_LINUX_MODULE_H__
#include "kernel.h"
#include "init.h"
static inline bool try_module_get(void *m) { (void)m; return true; }
static inline void module_put(void *m) { (void)m; }
/* macOS 无 module_alias 字符串表：static 声明即可（sound/core/sound.c 用） */
#define MODULE_ALIAS(x)
#define MODULE_ALIAS_CHARDEV_MAJOR(major)
#endif
