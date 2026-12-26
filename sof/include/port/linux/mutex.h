/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef __PORT_LINUX_MUTEX_H__
#define __PORT_LINUX_MUTEX_H__
#include "kernel.h"
#define mutex_lock_nested(m, s)		mutex_lock(m)
#define mutex_lock_interruptible(m)	port_mutex_lock_interruptible(m)
#define mutex_trylock(m)		port_mutex_trylock(m)
#define mutex_is_locked(m)		0
#endif
