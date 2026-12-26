#ifndef _PORT_HIGHMEM_H_H
#define _PORT_HIGHMEM_H_H
#include <linux/types.h>
static inline void *kmap(void *p) { return p; }
static inline void kunmap(void *p) { (void)p; }
#endif
