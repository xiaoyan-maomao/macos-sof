/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * linux/kdev_t.h shim：dev_t 拆解宏，与上游一致。
 * 端口无字符设备号分配（register_chrdev 是 no-op），但 sound_core.c
 * 的 sound_devnode() 要用 MAJOR() 判断是不是 OSS 主设备号。
 */
#ifndef __PORT_LINUX_KDEV_T_H__
#define __PORT_LINUX_KDEV_T_H__
#include <linux/types.h>

typedef unsigned int u_kernel_dev_t;

#define MINORBITS		20
#define MINORMASK		((1U << MINORBITS) - 1)

#define MAJOR(dev)		((unsigned int)((dev) >> MINORBITS))
#define MINOR(dev)		((unsigned int)((dev) & MINORMASK))
#define MKDEV(ma, mi)		(((unsigned int)(ma) << MINORBITS) | (unsigned int)(mi))

#endif /* __PORT_LINUX_KDEV_T_H__ */