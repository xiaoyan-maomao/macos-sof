#ifndef __PORT_LINUX_UNITS_H__
#define __PORT_LINUX_UNITS_H__
/*
 * 上游 include/linux/units.h 的 SI 词头与比值常量。da7213.c 实际使用
 * MEGA（fin_min_rate 计算），其余为上游同值补充。
 */
#include <linux/kernel.h>

#define KILO	1000UL
#define MEGA	1000000UL
#define GIGA	1000000000UL
#define TERAP	1000000000000UL

#define MICRO	1000000ULL
#define NANO	1000000000ULL

#define HZ_PER_KHZ	1000UL
#define HZ_PER_MHZ	1000000UL

#define MILLION		1000000L
#define BILLION		1000000000L
#endif
