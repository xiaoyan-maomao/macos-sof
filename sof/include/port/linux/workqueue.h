/* SPDX-License-Identifier: BSD-3-Clause */
/* Linux API shim: everything lives in kernel.h for this port. */
#ifndef __PORT_LINUX_WORKQUEUE_H__
#define __PORT_LINUX_WORKQUEUE_H__
#include "kernel.h"
/* 上游 workqueue.h 链式 include <linux/timer.h>（rt5663 等依赖该链） */
#include "timer.h"
#define delayed_work_pending(wq) (0)
#endif
