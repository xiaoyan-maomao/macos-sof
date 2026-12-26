#ifndef __PORT_LINUX_NOTIFIER_H__
#define __PORT_LINUX_NOTIFIER_H__
#include "kernel.h"
/*
 * 上游签名对齐：blocking/atomic notifier 的 API 收链表头结构体指针
 * （struct blocking_notifier_head*），不是二级指针。soc-jack.c 传
 * &jack->notifier（blocking_notifier_head*）。
 * 本移植层通知链无订阅者执行（call_chain 返回 NOTIFY_OK 的 no-op 空桩）。
 *
 * TODO(未实现)：真正按链遍历 notifier_call 未移植；jack 状态通知当前
 * 无接收方。
 * ⚠️ 空指针/野指针风险：nb/h 为 NULL 时按 no-op 处理，不解引用。
 */
struct notifier_block {
	int (*notifier_call)(struct notifier_block *nb, unsigned long action, void *data);
	struct notifier_block *next;
	int priority;
};

struct blocking_notifier_head {
	struct notifier_block *head;
};

struct atomic_notifier_head {
	struct notifier_block *head;
};

#define BLOCKING_INIT_NOTIFIER_HEAD(x) do { if (x) (x)->head = NULL; } while (0)
#define ATOMIC_INIT_NOTIFIER_HEAD(x) do { if (x) (x)->head = NULL; } while (0)
#define NOTIFY_DONE		0x0000
#define NOTIFY_OK		0x0001
#define NOTIFY_BAD		(NOTIFY_DONE | 0x80000000)

static inline int blocking_notifier_chain_register(struct blocking_notifier_head *h,
						   struct notifier_block *nb)
{ (void)h; (void)nb; return 0; }
static inline int blocking_notifier_chain_unregister(struct blocking_notifier_head *h,
						     struct notifier_block *nb)
{ (void)h; (void)nb; return 0; }
static inline int atomic_notifier_chain_register(struct atomic_notifier_head *h,
						 struct notifier_block *nb)
{ (void)h; (void)nb; return 0; }
static inline int atomic_notifier_chain_unregister(struct atomic_notifier_head *h,
						   struct notifier_block *nb)
{ (void)h; (void)nb; return 0; }
static inline int blocking_notifier_call_chain(struct blocking_notifier_head *h,
					       unsigned long a, void *d)
{ (void)h; (void)a; (void)d; return NOTIFY_OK; }
static inline int atomic_notifier_call_chain(struct atomic_notifier_head *h,
					     unsigned long a, void *d)
{ (void)h; (void)a; (void)d; return NOTIFY_OK; }
#endif
