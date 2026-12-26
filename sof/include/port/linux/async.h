#ifndef __PORT_LINUX_ASYNC_H__
#define __PORT_LINUX_ASYNC_H__
#include "kernel.h"
typedef unsigned long async_cookie_t;
struct async_domain { int registered; };
#define ASYNC_DOMAIN_EXCLUSIVE(_name) struct async_domain _name = { .registered = 1 }
static inline void async_synchronize_full_domain(struct async_domain *d) { (void)d; }
static inline async_cookie_t async_schedule_domain(void (*f)(void *, async_cookie_t),
						   void *d, struct async_domain *dom)
{ (void)f; (void)d; (void)dom; return 0; }
static inline async_cookie_t async_schedule(void (*f)(void *, async_cookie_t), void *d) { (void)f; (void)d; return 0; }
static inline void async_synchronize_full(void) { }
static inline void async_synchronize_cookie(async_cookie_t c) { (void)c; }
#endif
