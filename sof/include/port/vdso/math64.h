#ifndef __PORT_VDSO_MATH64_H__
#define __PORT_VDSO_MATH64_H__
/*
 * 上游 vdso/math64.h 在 64 位平台只提供 div_u64/div_s64 的内联包装；
 * linux/math64.h 的移植版本已覆盖这些 API，这里仅满足包含链。
 */
#include <linux/kernel.h>
#endif
