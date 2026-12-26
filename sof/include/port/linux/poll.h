#ifndef _PORT_LINUX_POLL_H
#define _PORT_LINUX_POLL_H
#include <linux/types.h>
struct poll_table_struct { int dummy; };
typedef struct poll_table_struct poll_table;
typedef void (*poll_queue_proc)(void *file, void *wait_address, void *p);
static inline void poll_wait(void *file, void *wait_address, void *p)
{
	(void)file; (void)wait_address; (void)p;
}
#ifndef POLL_ERR
#define POLL_ERR        0x0008
#define POLL_HUP        0x0010
#endif
static inline int stream_open(struct inode *i, struct file *f) { (void)i; (void)f; return 0; }
#endif
