/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Tracepoint shim: the kernel trace infrastructure has no counterpart in a
 * kext, so every TRACE_EVENT/DEFINE_EVENT expands to an empty inline
 * function with the same signature.  The ported driver keeps its trace_*()
 * call sites untouched; they simply do nothing.
 */
#ifndef __PORT_LINUX_TRACEPOINT_H__
#define __PORT_LINUX_TRACEPOINT_H__
#include "kernel.h"

#define TP_PROTO(args...)	args
#define TP_ARGS(args...)	args
#define TP_STRUCT__entry(args...)
#define TP_fast_assign(args...)
#define TP_printk(args...)
#define TP_cond(args...)
#define TP_CONDITION(c)		(c)
#define __entry			struct __tp_dummy
#define __assign(...)
#define __print(...)
#define TRACE_DEFINE_ENUM(x)
#define TRACE_DEFINE_SIZEOF(x)
#define __string(a, b)		const char *a
#define __array(a, b, c)	a b[c]
#define __dynamic_array(a, b, c)	a b[0]
#define __bitmask(a, b, c)	unsigned long *a
#define __cpumask(a)		unsigned long *a
#define __rel_loc_array(a, b, c)	a b[0]
#define __rel_loc_string(a, b)	const char *a
#define DECLARE_EVENT_CLASS(name, proto, args, tstruct, assign, print)
#define DEFINE_EVENT(tmpl, name, proto, args) \
	static inline void trace_##name(proto) { }
#define DEFINE_EVENT_PRINT(tmpl, name, proto, args, print) \
	static inline void trace_##name(proto) { }
#define DEFINE_EVENT_CONDITION(tmpl, name, proto, args, cond) \
	static inline void trace_##name(proto) { }
#define DEFINE_EVENT_FN(tmpl, name, proto, args, reg, unreg) \
	static inline void trace_##name(proto) { }
#define DEFINE_EVENT_RELAY(tmpl, name, proto, args) \
	static inline void trace_##name(proto) { }
#define TRACE_EVENT(name, proto, args, tstruct, assign, print) \
	static inline void trace_##name(proto) { }
#define TRACE_EVENT_FN(name, proto, args, tstruct, assign, print, reg, unreg) \
	static inline void trace_##name(proto) { }
#define TRACE_EVENT_FN_COND(name, proto, args, tstruct, assign, print, reg, unreg, cond) \
	static inline void trace_##name(proto) { }
#define TRACE_EVENT_CONDITION(name, proto, args, tstruct, assign, print, cond) \
	static inline void trace_##name(proto) { }
#define TRACE_EVENT_INJECT(name, proto, args, tstruct, assign, print, inject) \
	static inline void trace_##name(proto) { }
#define TRACE_EVENT_NOP(...)
#define TRACE_EVENT_FLAGS(name, value)
#define TRACE_EVENT_PERF_PERM(name, expr)
#define TRACE_EVENT_TYPE(name, type)

#endif
