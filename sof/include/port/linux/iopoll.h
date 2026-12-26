/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef __PORT_LINUX_IOPOLL_H__
#define __PORT_LINUX_IOPOLL_H__
#include "kernel.h"

#define read_poll_timeout(op, val, cond, sleep_us, timeout_us, sleep_before, args...) \
({										\
	u64 __start = 0;							\
	unsigned long __elapsed = 0;						\
	int __ret;								\
	(void)__start;								\
	for (;;) {								\
		(val) = op(args);						\
		if (cond) { __ret = 0; break; }					\
		if ((timeout_us) && __elapsed >= (timeout_us)) {		\
			(val) = op(args);					\
			__ret = (cond) ? 0 : -ETIMEDOUT;			\
			break;							\
		}								\
		if (sleep_us)							\
			udelay(sleep_us);					\
		__elapsed += (sleep_us) ? (sleep_us) : 1;			\
	}									\
	__ret;									\
})

#define readx_poll_timeout(op, addr, val, cond, sleep_us, timeout_us) \
	read_poll_timeout(op, val, cond, sleep_us, timeout_us, false, addr)

#define read_poll_timeout_atomic(op, val, cond, delay_us, timeout_us, sleep_before, args...) \
	read_poll_timeout(op, val, cond, delay_us, timeout_us, sleep_before, args)

#define readx_poll_timeout_atomic(op, addr, val, cond, delay_us, timeout_us) \
	read_poll_timeout(op, val, cond, delay_us, timeout_us, false, addr)

#endif
