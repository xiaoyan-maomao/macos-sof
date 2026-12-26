#ifndef _PORT_LINUX_PM_QOS_H
#define _PORT_LINUX_PM_QOS_H
#include <linux/types.h>
struct pm_qos_request { int dummy; };
static inline void pm_qos_add_request(struct pm_qos_request *r, int p, int v) { (void)r; (void)p; (void)v; }
static inline void pm_qos_remove_request(struct pm_qos_request *r) { (void)r; }
#endif
