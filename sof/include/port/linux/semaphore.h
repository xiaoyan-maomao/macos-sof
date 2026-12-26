#ifndef __PORT_LINUX_SEMAPHORE_H__
#define __PORT_LINUX_SEMAPHORE_H__
/*
 * 最小信号量 shim：nau8825 用 sema_init/down/up 保护内部状态。
 * 本移植层 codec probe/PCM 路径均为串行上下文，计数信号量退化为
 * 无竞争直通。
 *
 * TODO(未实现)：真实计数信号量未移植。
 * ⚠️ 空指针/野指针风险：s 由调用方保证（驱动私有结构的成员）；
 * down() 在本移植层永不阻塞、永不失败，若未来引入并发访问方
 * 必须先移植真正的阻塞语义。
 */
#include "kernel.h"

struct semaphore {
	int count;
};

static inline void sema_init(struct semaphore *s, int val)
{
	if (s)
		s->count = val;
}

static inline void down(struct semaphore *s)
{
	(void)s;
}

static inline int down_interruptible(struct semaphore *s)
{
	(void)s;
	return 0;
}

static inline int down_timeout(struct semaphore *s, long jiffies)
{
	(void)s; (void)jiffies;
	return 0;
}

static inline int down_trylock(struct semaphore *s)
{
	(void)s;
	return 0;
}

static inline void up(struct semaphore *s)
{
	(void)s;
}
#endif
