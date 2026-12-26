#ifndef __PORT_LINUX_IO64_H__
#define __PORT_LINUX_IO64_H__
#include "io.h"
static inline u64 lo_hi_readq(const volatile void *addr)
{
	u64 lo = readl(addr);
	u64 hi = readl((const volatile u8 *)addr + 4);
	return lo | (hi << 32);
}
static inline void lo_hi_writeq(u64 val, volatile void *addr)
{
	writel((u32)val, addr);
	writel((u32)(val >> 32), (volatile u8 *)addr + 4);
}
#define readq lo_hi_readq
#define writeq lo_hi_writeq
#endif
