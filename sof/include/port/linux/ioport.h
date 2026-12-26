/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * linux/ioport.h shim：sound/core/misc.c 等只需要 struct resource 的
 * 形状和 release_resource()/release_and_free_resource 的 API 面。
 * macOS 没有 PCI/设备 I/O 端口资源的概念，这里退化为不可分配的哑结构。
 */
#ifndef _PORT_LINUX_IOPORT_H_H
#define _PORT_LINUX_IOPORT_H_H
#include <linux/types.h>

typedef unsigned long long resource_size_t;

struct resource {
	resource_size_t start;
	resource_size_t end;
	const char *name;
	unsigned long flags;
	struct resource *parent, *sibling, *child;
};

#define IORESOURCE_BITS		0x000000ff
#define IORESOURCE_TYPE_BITS	0x00001f00
#define IORESOURCE_IO		0x00000100
#define IORESOURCE_MEM		0x00000200
#define IORESOURCE_IRQ		0x00000400
#define IORESOURCE_DMA		0x00000800
#define IORESOURCE_BUSY		0x80000000

/*
 * TODO(未实现)：macOS 无设备资源树。
 * ⚠️ 空指针风险：调用方（sound/core/misc.c 的 release_and_free_resource）
 * 已先判空 res 才调用；这里只做去链标记，返回 0 表示"已释放"。
 */
static inline int release_resource(struct resource *res)
{
	(void)res;	/* 无资源树可摘 */
	return 0;
}

#endif