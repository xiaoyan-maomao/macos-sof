#ifndef __PORT_LINUX_TIMER_H__
#define __PORT_LINUX_TIMER_H__
/*
 * 最小 timer shim：rt5663 等驱动在私有结构里声明 struct timer_list 字段
 * 但当前策展路径不触发其回调（grep 确认无 setup_timer/mod_timer 调用）。
 *
 * TODO(未实现)：内核定时器模型未移植（无到期分发）。
 * ⚠️ 空指针/野指针风险：若未来驱动真的 mod_timer，将静默不触发——
 * 必须先移植真正的定时器机制，不要依赖本结构做功能逻辑。
 */
#include "kernel.h"

struct timer_list {
	unsigned long expires;
	void (*function)(unsigned long);
	unsigned long data;
	unsigned int flags;
};

#define TIMER_DEFERRABLE	0x1

static inline void timer_setup(struct timer_list *t,
			       void (*fn)(struct timer_list *), unsigned int f)
{
	(void)t; (void)fn; (void)f;
}
static inline void setup_timer(struct timer_list *t,
			       void (*fn)(unsigned long), unsigned long data)
{
	t->function = fn;
	t->data = data;
}
static inline int mod_timer(struct timer_list *t, unsigned long expires)
{
	(void)t; (void)expires;
	return 0;
}
static inline int del_timer(struct timer_list *t)
{
	(void)t;
	return 0;
}
static inline int del_timer_sync(struct timer_list *t)
{
	(void)t;
	return 0;
}
static inline int timer_pending(const struct timer_list *t)
{
	(void)t;
	return 0;
}
#endif
