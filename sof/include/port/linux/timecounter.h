#ifndef _PORT_LINUX_TIMECOUNTER_H
#define _PORT_LINUX_TIMECOUNTER_H
#include <linux/clocksource.h>
struct timecounter {
	struct cyclecounter *cc;
	u64 cycle_last;
	u64 nsec;
};
static inline void timecounter_init(struct timecounter *tc, struct cyclecounter *cc, u64 start)
{ (void)start; tc->cc = cc; tc->cycle_last = 0; tc->nsec = 0; }
static inline u64 timecounter_read(struct timecounter *tc) { (void)tc; return 0; }
static inline u64 timecounter_cyc2time(const struct timecounter *tc, u64 t) { (void)tc; (void)t; return 0; }
#endif
