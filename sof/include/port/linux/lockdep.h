#ifndef __PORT_LINUX_LOCKDEP_H__
#define __PORT_LINUX_LOCKDEP_H__
#include "kernel.h"
#ifndef lockdep_assert_held
#define lockdep_assert_held(l)		do { } while (0)
#endif
#define lockdep_assert_held_once(l)	do { } while (0)
#define lockdep_is_held(l)		1
#define lockdep_assert_not_held(l)	do { } while (0)
#endif
