#ifndef _PORT_LINUX_REFCOUNT_H
#define _PORT_LINUX_REFCOUNT_H
#include <linux/types.h>
/* 最小 refcount 桩（macOS 单线程/无内核引用计数语义） */
typedef struct { int refs; } refcount_t;
#define REFCOUNT_INIT(n)        { .refs = (n) }
static inline void refcount_set(refcount_t *r, int n) { r->refs = n; }
static inline int refcount_read(const refcount_t *r) { return r->refs; }
static inline void refcount_inc(refcount_t *r) { r->refs++; }
static inline void refcount_dec(refcount_t *r) { r->refs--; }
static inline int refcount_dec_and_test(refcount_t *r) { return --r->refs == 0; }
static inline int refcount_inc_not_zero(refcount_t *r) { return r->refs > 0; }
static inline int refcount_add_not_zero(int n, refcount_t *r) { r->refs += n; return r->refs > 0; }
#endif
