#ifndef _PORT_LINUX_TIME64_H
#define _PORT_LINUX_TIME64_H
#include <linux/types.h>
#ifndef _PORT_TIMESPEC64_DEF
#define _PORT_TIMESPEC64_DEF
struct timespec64 { long long tv_sec; long tv_nsec; };
static inline struct timespec64 ns_to_timespec64(long long nsec) { struct timespec64 ts = {0, 0}; (void)nsec; return ts; }
#endif
#endif
