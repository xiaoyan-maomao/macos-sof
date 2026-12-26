#ifndef _PORT_HRTIMER_H_H
#define _PORT_HRTIMER_H_H
#include <linux/types.h>
struct hrtimer { int dummy; };
static inline void hrtimer_init(struct hrtimer *t, int c, int m) { (void)t; (void)c; (void)m; }
static inline int hrtimer_start(struct hrtimer *t, long long e, int m) { (void)t; (void)e; (void)m; return 0; }
static inline int hrtimer_cancel(struct hrtimer *t) { (void)t; return 0; }
#endif
