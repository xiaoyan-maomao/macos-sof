/* port clocksource stub */
#ifndef _PORT_LINUX_CLOCKSOURCE_H
#define _PORT_LINUX_CLOCKSOURCE_H
#include <linux/types.h>
#define CLOCKSOURCE_MASK(bits) (((bits) < 64) ? ((1ULL << (bits)) - 1) : ~0ULL)
struct cyclecounter {
	u64 (*read)(const struct cyclecounter *cc);
	u64 mask;
	u32 mult;
	u32 shift;
};
static inline void clocks_calc_mult_shift(u32 *mult, u32 *shift, u32 from, u32 to, u32 maxsec)
{ (void)from; (void)to; (void)maxsec; *mult = 1; *shift = 0; }
#endif
