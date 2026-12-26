#ifndef _PORT_THREADS_H_H
#define _PORT_THREADS_H_H
#include <linux/types.h>
struct task_struct { int dummy; };
static inline struct task_struct *get_pid_task(void *p, int t) { (void)p; (void)t; return 0; }
#endif
