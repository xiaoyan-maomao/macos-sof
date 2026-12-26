/* SPDX-License-Identifier: BSD-3-Clause */
/* request_threaded_irq() is served by a filter interrupt event source. */
#ifndef __PORT_LINUX_INTERRUPT_H__
#define __PORT_LINUX_INTERRUPT_H__
#include "kernel.h"
#include "device.h"
#include "pci.h"

typedef int irqreturn_t;
#define IRQ_NONE	0
#define IRQ_HANDLED	1
#define IRQ_WAKE_THREAD	2

#define IRQF_SHARED	0x00000080
#define IRQF_ONESHOT	0x00002000
#define IRQF_TRIGGER_RISING	0x1
#define IRQF_TRIGGER_FALLING	0x2
#define IRQF_TRIGGER_HIGH	0x4
#define IRQF_TRIGGER_LOW	0x8
#define IRQF_NO_AUTOEN	0x4000
#define IRQF_PROBE_SHARED 0x100

typedef irqreturn_t (*irq_handler_t)(int irq, void *dev_id);

int port_request_threaded_irq(unsigned int irq, irq_handler_t handler,
			      irqreturn_t (*thread_fn)(int, void *),
			      unsigned long flags, const char *name, void *dev_id);
void port_free_irq(unsigned int irq, void *dev_id);

#define request_threaded_irq(irq, h, t, f, n, d) \
	port_request_threaded_irq((irq), (h), (t), (f), (n), (d))
#define free_irq(irq, d)	port_free_irq((irq), (d))

/* 普通 request_irq 等价于无线程回调的 threaded 版本 */
#define request_irq(irq, h, f, n, d) \
	port_request_threaded_irq((irq), (h), NULL, (f), (n), (d))

/*
 * devm 版本：本移植层的 IRQ 生命周期由 teardown 顺序管理（port_sof_
 * teardown 显式 free），这里仅转发。
 */
#define devm_request_irq(dev, irq, h, f, n, d) \
	port_request_threaded_irq((irq), (h), NULL, (f), (n), (d))
#define devm_free_irq(dev, irq, d)	port_free_irq((irq), (d))
/* devm 版本：dev 不参与管理，直接转发；irq<=0 时由上层保证不会调用 */
#define devm_request_threaded_irq(dev, irq, h, t, f, n, d) \
	port_request_threaded_irq((irq), (h), (t), (f), (n), (d))
#define disable_irq(irq)	do { } while (0)
#define enable_irq(irq)		do { } while (0)
#define synchronize_irq(irq)	do { } while (0)
#define disable_irq_nosync(irq)	do { } while (0)

struct pci_dev *port_current_pci(void);

#endif
