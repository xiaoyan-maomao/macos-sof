#ifndef __PORT_ASM_DIV64_H__
#define __PORT_ASM_DIV64_H__
/*
 * x86_64 通用 do_div（除法就地修改并返回余数）。与 kernel.h 的定义一致，
 * 双方都带 #ifndef 守卫，任意 include 顺序皆可。
 * 注意：本文件不 include kernel.h——上游 asm/div64.h 也不依赖它，而
 * linux/math64.h 的移植版本依赖此处先行提供 do_div。
 */
#include <linux/types.h>

#ifndef do_div
#define do_div(n, base) ({						\
	u32 __base = (u32)(base);					\
	u32 __rem = (u32)((u64)(n) % __base);				\
	(n) = (u64)(n) / __base;					\
	__rem;								\
})
#endif

#endif
