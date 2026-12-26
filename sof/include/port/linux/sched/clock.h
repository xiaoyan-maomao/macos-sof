#ifndef _PORT_SCHED_CLOCK_H_H
#define _PORT_SCHED_CLOCK_H_H
#include <linux/types.h>
static inline long long local_clock(void) { return 0; }
#endif
