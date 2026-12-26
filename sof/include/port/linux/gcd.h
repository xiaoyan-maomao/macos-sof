#ifndef __PORT_LINUX_GCD_H__
#define __PORT_LINUX_GCD_H__
/*
 * gcd/lcm 内联实现（kernel.h 已有 gcd），满足上游 <linux/gcd.h> 包含链
 *（rl6231.c 等）。
 * ⚠️ 空指针/野指针风险：无（纯算术函数）。
 */
#include <linux/kernel.h>
#define lcm(a, b)	(((a) / gcd((a), (b))) * (b))
#define lcm_not_zero(a, b)	({ unsigned int __l = lcm((a), (b)); __l ? __l : (a) ? (b) : 0; })
#endif
