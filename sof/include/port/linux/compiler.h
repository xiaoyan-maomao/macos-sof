#ifndef __PORT_LINUX_COMPILER_H__
#define __PORT_LINUX_COMPILER_H__
#define __must_be_array(a)		0
#define __same_type(a, b)		__builtin_types_compatible_p(__typeof__(a), __typeof__(b))
#define __always_inline			inline __attribute__((always_inline))
#define __noinline			__attribute__((noinline))
#define __weak				__attribute__((weak))
#define __section(s)			__attribute__((section(s)))
#define __used				__attribute__((used))
#define __read_mostly
#define __ro_after_init
#define __force
#define __cleanup(f)			__attribute__((cleanup(f)))
#define __PASTE(a, b)			___PASTE(a, b)
#define ___PASTE(a, b)			a##b
#define __UNIQUE_ID(prefix)		__PASTE(__PASTE(__UNIQUE_ID_, prefix), __COUNTER__)
#define __nonnull_args(x)		__attribute__((nonnull (x)))
#define typeof_member(T, m)		__typeof__(((T *)0)->m)
#define typeof(x)			__typeof__(x)
#define __no_context_analysis
#define __acquires(x)
#define __releases(x)
#define __cond_acquires(c, x)
#define __must_hold(x)
#define __cond_lock(c, x)		(x)
#define __must_check			__attribute__((warn_unused_result))
#define __printf(a, b)			__attribute__((format(printf, a, b)))
#define __scanf(a, b)			__attribute__((format(scanf, a, b)))
#define __fallthrough			__attribute__((fallthrough))
#define __counted_by(m)
#define __counted_by_le(m)
#define __counted_by_be(m)
#define __guarded_by(x)
#define __pt_guarded_by(x)
#define __designated_init
#define __malloc
#define __nocast
#define __bitwise
#endif

#define ___PASTE(a, b) a##b
#define __PASTE(a, b) ___PASTE(a, b)
#define __ARG_PLACEHOLDER_1 0,
#define __take_second_arg(__ignored, val, ...) val
#define __is_defined(x) ___is_defined(x)
#define ___is_defined(val) ____is_defined(__ARG_PLACEHOLDER_##val)
#define ____is_defined(arg1_or_junk) __take_second_arg(arg1_or_junk 1, 0)
#ifndef typecheck
#define __typecheck(x, y) (1)
#define typecheck(type, x) ((type *)(x) == (type *)(x))
#define typecheck_fn(type, f) ((typeof(f) *)(f) == (typeof(f) *)(f))
#endif
