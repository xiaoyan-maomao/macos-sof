#ifndef _PORT_LINUX_KTIME_H
#define _PORT_LINUX_KTIME_H
#include <linux/types.h>
#include <linux/time64.h>
static inline void ktime_get_ts64(struct timespec64 *ts) { ts->tv_sec = 0; ts->tv_nsec = 0; }
static inline void ktime_get_real_ts64(struct timespec64 *ts) { ts->tv_sec = 0; ts->tv_nsec = 0; }
static inline void ktime_get_raw_ts64(struct timespec64 *ts) { ts->tv_sec = 0; ts->tv_nsec = 0; }
#endif
