#ifndef __PORT_LINUX_LOG2_H__
#define __PORT_LINUX_LOG2_H__
#include "kernel.h"
#define ilog2(n)	((unsigned int)(63 - __builtin_clzll((unsigned long long)(n))))
#define order_base_2(n) ((n) <= 1 ? 0 : ilog2((n) - 1) + 1)
#endif
