/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * macOS kernel compatibility layer for the Linux SOF driver sources.
 *
 * Only OS services live here.  No audio or DSP logic: the ported code keeps
 * its own control flow and this layer just maps the Linux kernel API onto
 * IOKit / libkern so that the unmodified sources compile and run.
 */

#ifndef __PORT_LINUX_KERNEL_H__
#define __PORT_LINUX_KERNEL_H__

#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOTypes.h>
#include <mach/mach_time.h>
#include <string.h>
#include <stdarg.h>
int vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);

/* XNU Kernel.framework 的 string.h 把 strcpy 定义成 3 参 _FORTIFY 宏
 *（#define strcpy(dst, src, len) __builtin___strcpy_chk(...)），
 * 而 Linux 源码一律按 2 参调用，这里去掉宏，回落到真正的 libc 函数。
 * 注意：strncpy 的 XNU 宏也是 3 参，与 Linux 习惯一致，不用动。 */
#undef strcpy

#include <sys/errno.h>
#include <linux/args.h>
#include <linux/cleanup.h>

/*
 * The ported sources are kernel code: tell the copied uapi headers to take
 * their kernel branches instead of pulling libc headers that a kext cannot
 * link against.
 */
#ifndef __KERNEL__
#define __KERNEL__ 1
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------- base types */
typedef unsigned char		u8;
typedef unsigned short		u16;
typedef unsigned int		u32;
typedef unsigned long long	u64;
typedef signed char		s8;
typedef short			s16;
typedef int			s32;
typedef long long		s64;

typedef u8			__u8;
typedef u16			__u16;
typedef u32			__u32;
typedef u64			__u64;
typedef s8			__s8;
typedef s16			__s16;
typedef s32			__s32;
typedef s64			__s64;

/* types the copied uapi headers expect from <linux/types.h> */
typedef long			__kernel_long_t;
typedef unsigned long		__kernel_ulong_t;
typedef unsigned long kernel_ulong_t;
typedef long long		__kernel_off_t;
typedef int			__kernel_pid_t;
struct __kernel_timespec {
	long long		tv_sec;
	long long		tv_nsec;
};
typedef u16			__le16;
typedef u32			__le32;
typedef u64			__le64;
typedef u16			__be16;
typedef u32			__be32;
typedef u64			__be64;

typedef unsigned long		uintptr_t_t;
typedef unsigned long		dma_addr_t;
typedef unsigned long long	phys_addr_t;
typedef unsigned int		gfp_t;
typedef long long		loff_t;
typedef unsigned long		size_t_t;

#include <stdbool.h>
#ifndef true
#define true	1
#endif
#ifndef false
#define false	0
#endif

#ifndef NULL
#define NULL	((void *)0)
#endif

typedef struct {
	int counter;
} atomic_t;

#define ATOMIC_INIT(i)		{ (i) }
static inline int atomic_read(const atomic_t *v) { return v->counter; }
static inline void atomic_set(atomic_t *v, int i) { v->counter = i; }
static inline void atomic_inc(atomic_t *v) { v->counter++; }
static inline void atomic_dec(atomic_t *v) { v->counter--; }
/* 上游 atomic：dec 后为 0 返回真（sound/core.h 的 power_ref 释放路径） */
static inline int atomic_dec_and_test(atomic_t *v)
{
	if (!v)
		return 0;
	return --v->counter == 0;
}
/* 上游 atomic：非 0 才 inc，成功返回真（hdac_device.c 的 in_pm 计数） */
static inline int atomic_inc_not_zero(atomic_t *v)
{
	if (!v || v->counter == 0)
		return 0;
	v->counter++;
	return 1;
}
/* 上游 atomic：dec 但保底不为负，返回新值（<=0 表示没减） */
static inline int atomic_dec_if_positive(atomic_t *v)
{
	if (!v || v->counter <= 0)
		return v ? v->counter : 0;
	v->counter--;
	return v->counter;
}

/* --------------------------------------------------------------- compiler */
#define __init
#define __exit
#define __cold
#define __maybe_unused
#define __always_unused
#define __packed		__attribute__((packed))
#define __aligned(x)		__attribute__((aligned(x)))
#define __iomem
#define __force
#define __user
#define __must_check
#define __printf(a, b)		__attribute__((format(printf, a, b)))
#define __attribute_const__
#define fallthrough		__attribute__((fallthrough))
#define noinline		__attribute__((noinline))
#define unlikely(x)		__builtin_expect(!!(x), 0)
#define likely(x)		__builtin_expect(!!(x), 1)
#define barrier()		__asm__ __volatile__("" ::: "memory")
#define wmb()			barrier()
#define rmb()			barrier()
#define mb()			barrier()
#define smp_mb()		barrier()
#define READ_ONCE(x)		(*(volatile __typeof__(x) *)&(x))
#define WRITE_ONCE(x, v)	(*(volatile __typeof__(x) *)&(x) = (v))

/* --------------------------------------------------------------- helpers */
#ifndef ARRAY_SIZE
#define ARRAY_SIZE(a)		(sizeof(a) / sizeof((a)[0]))
#endif
#ifndef container_of
#define container_of(ptr, type, member) \
	((type *)((char *)(ptr) - offsetof(type, member)))
#endif
#define offsetofend(TYPE, MEMBER) \
	(offsetof(TYPE, MEMBER) + sizeof(((TYPE *)0)->MEMBER))

#define min(a, b)		((a) < (b) ? (a) : (b))
#define max(a, b)		((a) > (b) ? (a) : (b))
#define min_t(t, a, b)		((t)(a) < (t)(b) ? (t)(a) : (t)(b))
#define max_t(t, a, b)		((t)(a) > (t)(b) ? (t)(a) : (t)(b))
#define min3(a, b, c)		min(min(a, b), c)
#define max3(a, b, c)		max(max(a, b), c)
#define clamp(v, lo, hi)	min(max(v, lo), hi)
#define clamp_t(t, v, lo, hi)	min_t(t, max_t(t, v, lo), hi)
#define DIV_ROUND_UP(n, d)	(((n) + (d) - 1) / (d))
#define DIV_ROUND_CLOSEST(n, d)	(((n) + (d) / 2) / (d))
#define round_up(x, y)		((((x) + (y) - 1) / (y)) * (y))
#define round_down(x, y)	((x) / (y) * (y))
#define roundup(x, y)		round_up(x, y)
#define ALIGN(x, a)		(((x) + (a) - 1) & ~((a) - 1))
#define IS_ALIGNED(x, a)	(((x) & ((a) - 1)) == 0)
#define abs(x)			((x) < 0 ? -(x) : (x))
#define min_not_zero(x, y)		((x) == 0 ? (y) : ((y) == 0 ? (x) : ((x) < (y) ? (x) : (y))))
#define BIT(n)			(1UL << (n))
#define BIT_ULL(n)		(1ULL << (n))
#define GENMASK(h, l)		(((~0UL) << (l)) & (~0UL >> (63 - (h))))
#define GENMASK_ULL(h, l)	(((~0ULL) << (l)) & (~0ULL >> (63 - (h))))
#define BITS_PER_LONG		64
#define BITS_PER_BYTE		8
#define PAGE_SHIFT		12
#define PAGE_SIZE		(1UL << PAGE_SHIFT)
#define PFN_UP(x)		(((x) + PAGE_SIZE - 1) >> PAGE_SHIFT)
#define PFN_DOWN(x)		((x) >> PAGE_SHIFT)
#define PFN_PHYS(x)		((phys_addr_t)(x) << PAGE_SHIFT)
#define lower_32_bits(n)	((u32)((n) & 0xffffffff))
#define upper_32_bits(n)	((u32)(((n) >> 16) >> 16))
#define upper_16_bits(n)	((u16)((n) >> 16))

/* Linux <linux/bits.h> helpers used by the ported ALSA layer */
static inline int __ffs(unsigned long word)
{
	return word ? __builtin_ctzl(word) : 0;
}
static inline int __fls(unsigned long word)
{
	return word ? 63 - __builtin_clzl(word) : 0;
}
static inline int isdigit(int c)
{
	return c >= '0' && c <= '9';
}
static inline long strscpy(char *dst, const char *src, size_t count)
{
	size_t i;

	if (!count)
		return 0;
	for (i = 0; i + 1 < count && src[i]; i++)
		dst[i] = src[i];
	dst[i] = '\0';
	return (long)i;
}
static inline char *strstr(const char *haystack, const char *needle)
{
	const char *h, *n;

	if (!*needle)
		return (char *)haystack;
	for (; *haystack; haystack++) {
		h = haystack;
		n = needle;
		while (*h && *n && *h == *n) {
			h++;
			n++;
		}
		if (!*n)
			return (char *)haystack;
	}
	return NULL;
}
/* asm/div64.h 也提供同一宏（#ifndef 保护，两边 include 顺序皆可） */
#ifndef do_div
#define do_div(n, base) ({						\
	u32 __base = (u32)(base);					\
	u32 __rem = (u32)((u64)(n) % __base);				\
	(n) = (u64)(n) / __base;					\
	__rem;								\
})
#endif

#ifndef __DECLARE_FLEX_ARRAY
#define __DECLARE_FLEX_ARRAY(TYPE, NAME)				\
	struct { } __empty_ ## NAME;					\
	TYPE NAME[]
#endif
#ifndef DECLARE_FLEX_ARRAY
#define DECLARE_FLEX_ARRAY(TYPE, NAME)					\
	struct { struct { } __empty_ ## NAME; TYPE NAME[]; }
#endif
#ifndef struct_size
#define struct_size(p, member, count)					\
	(sizeof(*(p)) + (count) * sizeof((p)->member[0]))
#endif
#include <linux/kconfig.h>
#ifndef IS_BUILTIN
#define IS_BUILTIN(x)			0
#endif
#define check_add_overflow(a, b, d)	__builtin_add_overflow((a), (b), (d))
#define check_sub_overflow(a, b, d)	__builtin_sub_overflow((a), (b), (d))
#define check_mul_overflow(a, b, d)	__builtin_mul_overflow((a), (b), (d))
#define lockdep_assert_held(l)		do { } while (0)

/* userspace copies: the port only links kernel buffers */
static inline unsigned long copy_from_user(void *to, const void *from,
					   unsigned long n)
{
	memcpy(to, from, n);
	return 0;
}
static inline unsigned long copy_to_user(void *to, const void *from,
					 unsigned long n)
{
	memcpy(to, from, n);
	return 0;
}

extern void port_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/*
 * Bring-up guard: a missing BAR leaves sdev->bar[x] NULL, so register
 * accesses become "NULL + offset" (a low address) and would fault in the
 * kernel.  Catch those and degrade to a harmless access so the driver fails
 * cleanly instead of panicking.
 *
 * 注意：这里每次都记账，不再只警告一次。只警告一次的话，第一条警告会被
 * 日志环冲掉，之后所有访问都静默变成 0xffffffff / 静默丢写 —— 读的人会
 * 以为寄存器就是那个值，写的人会以为写成功了。
 */
static inline int port_mmio_bad(const volatile void *addr)
{
	static unsigned int bad_count;
	unsigned long a = (unsigned long)addr;

	if (a >= 0x100000)
		return 0;

	bad_count++;
	if (bad_count <= 32 || (bad_count % 64) == 0)
		port_log("sof: invalid MMIO access #%u at 0x%lx (missing BAR?)",
			 bad_count, a);
	return 1;
}

static inline u32 readl(const volatile void *addr)
{
	if (port_mmio_bad(addr))
		return 0xffffffffU;
	return *(const volatile u32 *)addr;
}
static inline void writel(u32 v, volatile void *addr) { if (!port_mmio_bad(addr)) *(volatile u32 *)addr = v; }
static inline u16 readw(const volatile void *addr) { if (port_mmio_bad(addr)) return 0xffffU; return *(const volatile u16 *)addr; }
static inline void writew(u16 v, volatile void *addr) { if (!port_mmio_bad(addr)) *(volatile u16 *)addr = v; }
static inline u8 readb(const volatile void *addr) { if (port_mmio_bad(addr)) return 0xffU; return *(const volatile u8 *)addr; }
static inline void writeb(u8 v, volatile void *addr) { if (!port_mmio_bad(addr)) *(volatile u8 *)addr = v; }
static inline void readsb(const volatile void *a, void *b, unsigned int c) { if (!port_mmio_bad(a)) memcpy(b, (const void *)a, c); }
static inline u64 readq(const volatile void *addr) { if (port_mmio_bad(addr)) return ~0ULL; return *(const volatile u64 *)addr; }
static inline void writeq(u64 v, volatile void *addr) { if (!port_mmio_bad(addr)) *(volatile u64 *)addr = v; }

/* -------------------------------------------------------------- logging */
extern void port_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#define KERN_ERR	""
#define KERN_WARNING	""
#define KERN_INFO	""
#define KERN_DEBUG	""

#define pr_err(fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define pr_warn(fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define pr_info(fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define pr_debug(fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define pr_debug_ratelimited(fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define pr_err_once(fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define pr_info_once(fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define dev_err(dev, fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define dev_warn(dev, fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define dev_info(dev, fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define dev_dbg(dev, fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define dev_err_probe(dev, ret, fmt, ...) ({ port_log("sof: " fmt, ##__VA_ARGS__); (ret); })
#define dev_err_once(dev, fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define dev_dbg_ratelimited(dev, fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define dev_err_ratelimited(dev, fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define dev_warn_ratelimited(dev, fmt, ...)	port_log("sof: " fmt, ##__VA_ARGS__)
#define DUMP_PREFIX_OFFSET	0
#define DUMP_PREFIX_ADDRESS	1
#define DUMP_PREFIX_NONE	2
static inline void print_hex_dump_debug(const char *prefix, int ptype, int rowsize,
					int groupsize, const void *buf, size_t len,
					bool ascii)
{ (void)prefix; (void)ptype; (void)rowsize; (void)groupsize; (void)buf; (void)len; (void)ascii; }
/* div64_u64_rem/div64_u64/div_s64 的上游正家是 linux/math64.h，勿在此重复 */

#define dev_info_once(dev, fmt, ...)		port_log("sof: " fmt, ##__VA_ARGS__)
#define dev_warn_once(dev, fmt, ...)		port_log("sof: " fmt, ##__VA_ARGS__)
#define dev_notice(dev, fmt, ...)		port_log("sof: " fmt, ##__VA_ARGS__)
#define dev_printk(lvl, dev, fmt, ...)		port_log("sof: " fmt, ##__VA_ARGS__)

#define WARN_ON(c)		({ int __c = !!(c); if (__c) port_log("sof: WARN at %s:%d", __FILE__, __LINE__); __c; })
#define WARN_ON_ONCE(c)		WARN_ON(c)
#define WARN(c, fmt, ...)	WARN_ON(c)
#define WARN_ONCE(c, fmt, ...)	WARN_ON(c)
#define BUG_ON(c)		WARN_ON(c)
#define BUILD_BUG_ON(c)		do { } while (0)
#define BUG()			do { } while (0)

/* ----------------------------------------------------------------- time */
#define HZ			1000
extern unsigned long port_jiffies(void);
#define jiffies			port_jiffies()
/*
 * roundup_pow_of_two：必须是编译期可求值的宏——SOC_ENUM_DOUBLE 的
 * .mask 字段在 static const 初始化里调它（sound/soc/soc.h 的宏），
 * static inline 函数调用不是 C 的常量表达式，clang 直接报
 * "initializer element is not a compile-time constant"。
 * __builtin_clzl 对常量参数折叠、对运行时参数也正确，一种写法两用。
 */
#define roundup_pow_of_two(n)						\
	((n) <= 1UL ? 1UL :						\
	 (1UL << (64 - __builtin_clzl((unsigned long)((n) - 1UL)))))
static inline int isalnum(int c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
/* 上游 ctype.h：ASCII 区间判定（init.c 的 safe_ascii_char 用） */
static inline int isascii(int c) { return c >= 0 && c <= 0x7f; }
/*
 * ffs/fls 不能再自己定义：macOS libkern/libkern.h 已有 extern 声明
 * （extern int ffs(unsigned int); extern int fls(unsigned int);），
 * static inline 版本会报 "static declaration follows non-static
 * declaration"。libkern 的两个是内核 KPI 符号，kext 加载期由内核
 * 提供；上游调用点（hda.c 的 ssp_num = fls(mask) - 1、jack.c 的
 * key = fls(SND_JACK_BTN_0) - fls(type) 等）掩码都在 32 位内，
 * unsigned long → unsigned int 的窄化在语义上无损。
 */
static inline int kstrtol(const char *s, unsigned int base, long *res) { char *e; long v = 0; (void)base; if (!s) return -EINVAL; while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; } e = (char *)s; *res = v; return e ? 0 : -EINVAL; }
/* kobj_to_dev 的真实实现 moved to linux/sysfs.h（struct device 有 kobj 成员后
 * 才做 container_of）。这里不再留 ((struct device *)0) 占位：那会让所有
 * 调用方拿到 NULL device，与"看起来非空"的假指针一样危险。 */
#define msecs_to_jiffies(m)	((unsigned long)(m))
#define usecs_to_jiffies(u)	((unsigned long)((u) / 1000 + 1))
#define jiffies_to_msecs(j)	((unsigned int)(j))
#define jiffies_to_usecs(j)	((unsigned int)((j) * 1000))
#define time_after(a, b)	((long)((b) - (a)) < 0)
#define time_before(a, b)	time_after(b, a)
#define time_after_eq(a, b)	((long)((a) - (b)) >= 0)
#define time_is_before_jiffies(a) time_after(jiffies, a)

static inline void udelay(unsigned long us) { IODelay((unsigned int)us); }
static inline void ndelay(unsigned long ns) { IODelay((unsigned int)((ns + 999) / 1000)); }
static inline void mdelay(unsigned long ms) { IOSleep((unsigned int)ms); }
static inline void msleep(unsigned int ms) { IOSleep(ms); }
static inline void usleep_range(unsigned long lo, unsigned long hi)
{
	(void)hi;
	if (lo < 1000)
		IODelay((unsigned int)lo);
	else
		IOSleep((unsigned int)(lo / 1000));
}
static inline void ssleep(unsigned int s) { IOSleep(s * 1000); }

/* ------------------------------------------------------------- allocation */
#define GFP_KERNEL	0
#define GFP_ATOMIC	0
#define GFP_DMA		0
#define GFP_DMA32	0
#define __GFP_ZERO	0
#define GFP_KERNEL_ACCOUNT 0

void *port_kmalloc(size_t size, gfp_t flags);
void port_kfree(const void *ptr);
void *port_kzalloc(size_t size, gfp_t flags);
void *port_kcalloc(size_t n, size_t size, gfp_t flags);
void *port_vzalloc(size_t size);
void port_vfree(const void *addr);
void *port_kmemdup(const void *src, size_t len, gfp_t flags);
char *port_kstrdup(const char *s, gfp_t flags);
char *port_kasprintf(gfp_t flags, const char *fmt, ...);
size_t port_ksize(const void *ptr);

#define kmalloc(size, f)	port_kmalloc(size, f)
#define kzalloc(size, f)	port_kzalloc(size, f)
#define kcalloc(n, s, f)	port_kcalloc(n, s, f)
#define kfree(p)		port_kfree(p)
#define kvzalloc(s, f)		port_vzalloc(s)
#define kvfree(p)		port_vfree(p)
#define vmalloc(s)		port_vzalloc(s)
#define vfree(p)		port_vfree(p)
/* 上游 kvcalloc/kvmalloc：端口统一落 IOKit 分配（kvcalloc 用于
 * memalloc.c 的 sg fallback 页表，运行时走不到，实现仍真实分配） */
static inline void *kvcalloc(size_t n, size_t size, gfp_t flags)
{
	return port_kcalloc(n, size, flags);
}
static inline void *kvmalloc(size_t size, gfp_t flags)
{
	return port_kmalloc(size, flags);
}
#define kmemdup(p, l, f)	port_kmemdup(p, l, f)
#define kstrdup(s, f)		port_kstrdup(s, f)
#define kasprintf(f, ...)	port_kasprintf(f, __VA_ARGS__)
#define kzalloc_obj(t)		port_kzalloc(sizeof(t), 0)
#define kmalloc_obj(t)		port_kmalloc(sizeof(t), 0)
#define kcalloc_obj(t, n)	port_kcalloc(n, sizeof(t), 0)
#define kzalloc_objs(t, n)	port_kcalloc(n, sizeof(t), 0)
#define kzalloc_flex(t, member, n)					\
	port_kzalloc(sizeof(t) + (n) * sizeof((t).member[0]), 0)
static inline void *port_krealloc_array(const void *p, size_t n, size_t size,
					gfp_t f)
{
	size_t bytes;
	void *np;

	if (size != 0 && n > (size_t)-1 / size)
		return NULL;
	bytes = n * size;
	np = port_kmalloc(bytes, f);
	if (np && p) {
		/* 只能拷贝旧分配的实际大小，按新大小拷贝会越界读旧块并崩溃 */
		size_t old = port_ksize(p);

		memcpy(np, p, old < bytes ? old : bytes);
	}
	if (p)
		port_kfree(p);
	return np;
}
static inline void *port_kmemdup_array(const void *src, size_t n, size_t size,
				       gfp_t f)
{
	size_t bytes = n * size;
	void *d = port_kmalloc(bytes, f);

	if (d && src)
		memcpy(d, src, bytes);
	return d;
}
#define krealloc_array(p, n, s, f)	port_krealloc_array((p), (n), (s), (f))
#define kmemdup_array(s, n, z, f)	port_kmemdup_array((s), (n), (z), (f))
/* 上游 kmalloc_array：乘法溢出防护后走 port_kmalloc */
static inline void *kmalloc_array(size_t n, size_t size, gfp_t flags)
{
	if (size != 0 && n > (size_t)-1 / size)
		return NULL;
	return port_kmalloc(n * size, flags);
}
#ifndef __counted_by
#define __counted_by(x)
#endif
#define devm_kzalloc(dev, size, f)	port_devm_kzalloc(dev, size, f)
#define devm_kcalloc(dev, n, s, f)	port_devm_kcalloc(dev, n, s, f)
#define devm_kmalloc(dev, size, f)	port_devm_kzalloc(dev, size, f)
#define devm_kfree(dev, p)		port_kfree(p)
#define devm_kstrdup(dev, s, f)		port_kstrdup(s, f)
#define devm_kmemdup(dev, src, len, f)	port_kmemdup(src, len, f)

extern void *port_devm_kzalloc(void *dev, size_t size, gfp_t flags);
extern void *port_devm_kcalloc(void *dev, size_t n, size_t size, gfp_t flags);

/* ------------------------------------------------------------------ list */
struct completion;
struct device;

struct list_head {
	struct list_head *next;
	struct list_head *prev;
};

#define LIST_HEAD_INIT(name)	{ &(name), &(name) }
#define LIST_HEAD(name)		struct list_head name = LIST_HEAD_INIT(name)

static inline void INIT_LIST_HEAD(struct list_head *list)
{
	list->next = list;
	list->prev = list;
}

static inline void __list_add(struct list_head *n, struct list_head *prev,
			      struct list_head *next)
{
	next->prev = n;
	n->next = next;
	n->prev = prev;
	prev->next = n;
}

static inline void list_add(struct list_head *n, struct list_head *head)
{
	__list_add(n, head, head->next);
}

static inline void list_add_tail(struct list_head *n, struct list_head *head)
{
	__list_add(n, head->prev, head);
}

static inline void list_del(struct list_head *entry)
{
	/* 桩环境防御：未初始化/空 list 的误删在 Linux 是 UB，这里显式拒绝 */
	if (!entry || !entry->prev || !entry->next)
		return;
	entry->prev->next = entry->next;
	entry->next->prev = entry->prev;
	entry->next = entry->prev = NULL;
}

static inline void list_del_init(struct list_head *entry)
{
	list_del(entry);
	INIT_LIST_HEAD(entry);
}

static inline int list_empty(const struct list_head *head)
{
	return head->next == head;
}

/* 上游 list.h：single 判定（sound/core/pcm_native.c 的 group 清理用） */
static inline int list_is_singular(const struct list_head *head)
{
	return !list_empty(head) && head->next == head->prev;
}

static inline void list_move(struct list_head *l, struct list_head *h)
{
	list_del(l);
	list_add(l, h);
}
static inline void list_move_tail(struct list_head *l, struct list_head *h)
{
	list_del(l);
	list_add_tail(l, h);
}

#define list_entry(ptr, type, member)	container_of(ptr, type, member)
#define list_first_entry(ptr, type, member) list_entry((ptr)->next, type, member)
#define list_first_entry_or_null(ptr, type, member) \
	(list_empty(ptr) ? NULL : list_first_entry(ptr, type, member))
#define list_prev_entry(pos, member) \
	list_entry((pos)->member.prev, __typeof__(*(pos)), member)
#define list_next_entry(pos, member) \
	list_entry((pos)->member.next, __typeof__(*(pos)), member)
#define list_for_each(pos, head) \
	for (pos = (head)->next; pos != (head); pos = pos->next)
#define list_for_each_safe(pos, n, head) \
	for (pos = (head)->next, n = pos->next; pos != (head); pos = n, n = pos->next)
#define list_for_each_entry(pos, head, member) \
	for (pos = list_first_entry(head, __typeof__(*pos), member); \
	     &pos->member != (head); pos = list_next_entry(pos, member))
#define list_for_each_entry_safe(pos, n, head, member) \
	for (pos = list_first_entry(head, __typeof__(*pos), member), \
	     n = list_next_entry(pos, member); \
	     &pos->member != (head); \
	     pos = n, n = list_next_entry(n, member))
#define list_for_each_entry_continue_reverse(pos, head, member)\
	for ((pos) = list_prev_entry(pos, member); &(pos)->member != (head); (pos) = list_prev_entry(pos, member))
#define list_for_each_entry_reverse(pos, head, member) \
	for (pos = list_entry((head)->prev, __typeof__(*pos), member); \
	     &pos->member != (head); pos = list_entry(pos->member.prev, __typeof__(*pos), member))
/* 上游 list.h：倒序遍历（device.c 的 sorted insert 与 release 用） */
#define list_for_each_prev(pos, head) \
	for (pos = (head)->prev; pos != (head); pos = pos->prev)
#define list_last_entry(ptr, type, member) \
	list_entry((ptr)->prev, type, member)
#define list_for_each_entry_safe_reverse(pos, n, head, member)		\
	for (pos = list_prev_entry(list_last_entry(head, __typeof__(*pos), member), member), \
	     n = list_prev_entry(pos, member);				\
	     &pos->member != (head);					\
	     pos = n, n = list_prev_entry(n, member))

/* -------------------------------------------------------------- locking */
typedef struct {
	IOSimpleLock *lock;
} spinlock_t;

static inline void spin_lock_init(spinlock_t *l) { l->lock = IOSimpleLockAlloc(); }
static inline void spin_lock(spinlock_t *l) { if (l->lock) IOSimpleLockLock(l->lock); }
static inline void spin_unlock(spinlock_t *l) { if (l->lock) IOSimpleLockUnlock(l->lock); }

static inline unsigned long port_irq_save(void)
{
	return 0;
}

#define spin_lock_irqsave(l, flags) do { (flags) = port_irq_save(); spin_lock(l); } while (0)
#define spin_unlock_irqrestore(l, flags) do { (void)(flags); spin_unlock(l); } while (0)
#define spin_lock_irq(l)	spin_lock(l)
#define spin_unlock_irq(l)	spin_unlock(l)
#define spin_lock_bh(l)		spin_lock(l)

struct mutex {
	IOLock *lock;
};
typedef struct mutex mutex_t;
static inline void mutex_init(struct mutex *m) { m->lock = IOLockAlloc(); }
static inline void mutex_destroy(struct mutex *m) { if (m->lock) IOLockFree(m->lock); }
static inline void mutex_lock(struct mutex *m) { if (m->lock) IOLockLock(m->lock); }
#define DEFINE_MUTEX(x)	struct mutex x = { .lock = 0 }
static inline void mutex_unlock(struct mutex *m) { if (m->lock) IOLockUnlock(m->lock); }

/* ------------------------------------------------------------- completion */
struct completion {
	IOLock *lock;
	int done;
};

void port_init_completion(struct completion *c);
void port_reinit_completion(struct completion *c);
void port_complete(struct completion *c);
unsigned long port_wait_for_completion_timeout(struct completion *c, unsigned long j);

#define init_completion(c)		port_init_completion(c)
#define reinit_completion(c)		port_reinit_completion(c)
static inline void complete(struct completion *c) { port_complete(c); }
static inline void complete_all(struct completion *c) { port_complete(c); }
#define wait_for_completion(c)		port_wait_for_completion_timeout(c, 0x7fffffffUL)
#define wait_for_completion_timeout(c, t) port_wait_for_completion_timeout(c, t)
#define completion_done(c)		((c)->done)
/* 上游 wait.h：声明在栈上的 completion（DECLARE_COMPLETION_ONSTACK）。
 * 端口 completion 无动态初始化需求，零初始化即可，lock 由
 * port_init_completion 惰性创建。 */
#define DECLARE_COMPLETION_ONSTACK(n)	struct completion n = { NULL, 0 }

/* ------------------------------------------------------------ wait queues */
struct wait_queue_head {
	IOLock *lock;
};

typedef struct wait_queue_head wait_queue_head_t;

#define init_waitqueue_head(w)		do { (w)->lock = IOLockAlloc(); } while (0)
#define wake_up(w)			do { } while (0)
#define wake_up_all(w)			do { } while (0)
#define wake_up_interruptible(w)	do { } while (0)

/*
 * 软中断线程（SOF 的 IPC 线程）跑在 IOAudio 的 workloop 上。IOAudio 的
 * start/stop 也在同一个 workloop 上执行，若在那里等 IPC 回复，workloop
 * 被占住，线程化中断就永远得不到调度。port_wait_poll() 在等待期间直接从
 * 当前线程调用一次已注册的线程中断处理函数，把回复从门铃寄存器取回来。
 * 该钩子只在 Audio 引擎的数据面操作期间开启（port_wait_pump_*）。
 */
#ifdef __cplusplus
extern "C" {
#endif
void port_wait_poll(void);
void port_wait_pump_enter(void);
void port_wait_pump_leave(void);
#ifdef __cplusplus
}
#endif

/* wait_event_* are polled: the predicate is re-evaluated every millisecond,
 * which is accurate enough for the driver bring-up paths that use them. */
#define wait_event_timeout(wq, cond, timeout)				\
({									\
	unsigned long __to = (timeout);					\
	unsigned long __el = 0;						\
	int __ret = 1;							\
	while (!(cond)) {						\
		if (__el >= __to) { __ret = 0; break; }			\
		port_wait_poll();					\
		IOSleep(1);						\
		__el++;							\
	}								\
	__ret;								\
})
#define wait_event(wq, cond)		wait_event_timeout(wq, cond, 0x7fffffffUL)
#define wait_event_interruptible(wq, cond)	wait_event(wq, cond)

/* ------------------------------------------------------------ workqueues */
struct work_struct {
	void (*func)(struct work_struct *work);
	void *data;
};

struct delayed_work {
	struct work_struct work;
	unsigned long delay;
};

#define INIT_WORK(w, f)			do { (w)->func = (f); } while (0)
#define INIT_DELAYED_WORK(w, f)		do { (w)->work.func = (f); } while (0)
#define schedule_work(w)		port_schedule_work(w, 0)
#define queue_work(q, w)		port_schedule_work(w, 0)
#define queue_delayed_work(q, w, d)	port_schedule_work(&(w)->work, d)
#define mod_delayed_work(q, w, d)	port_schedule_work(&(w)->work, d)
#define schedule_delayed_work(w, d)	port_schedule_work(&(w)->work, d)
#define cancel_work_sync(w)		port_cancel_work_sync(w)
#define cancel_delayed_work_sync(w)	((void)port_cancel_work_sync(&(w)->work))
#define cancel_delayed_work(w)		port_cancel_work_sync(&(w)->work)
#define flush_workqueue(q)		do { } while (0)
#define flush_work(w)			do { } while (0)
#define flush_delayed_work(w)		do { } while (0)
#define system_dfl_wq			((void *)0)
#define system_wq			((void *)0)
#define create_workqueue(n)		((void *)1)
#define create_singlethread_workqueue(n)	((void *)1)
#define destroy_workqueue(q)		do { } while (0)

int port_schedule_work(struct work_struct *work, unsigned long delay_ms);
bool port_cancel_work_sync(struct work_struct *work);

/* ---------------------------------------------------------------- misc */
#define THIS_MODULE	((void *)0)
#define module_init(fn)
#define module_exit(fn)
#define MODULE_LICENSE(x)
#define MODULE_AUTHOR(x)
#define MODULE_DESCRIPTION(x)
#define MODULE_DEVICE_TABLE(a, b)
#define MODULE_IMPORT_NS(ns)
#define MODULE_FIRMWARE(f)
#define EXPORT_SYMBOL(sym)
#define EXPORT_SYMBOL_NS(sym, ns)
#define EXPORT_TRACEPOINT_SYMBOL(sym)
#define EXPORT_TRACEPOINT_SYMBOL_GPL(sym)
#define EXPORT_SYMBOL_GPL(sym)
#define EXPORT_SYMBOL_NS_GPL(sym, ns)
#define EXPORT_DEV_PM_OPS(name)		const struct dev_pm_ops name
#define EXPORT_NS_DEV_PM_OPS(name, ns)	const struct dev_pm_ops name
#define module_param(a, b, c)
#define module_param_named(a, b, c, d)
#define module_param_array(a, b, c, d)
#define MODULE_PARM_DESC(a, b)
#define MODULE_SOFTDEP(x)
#define MODULE_ALIAS(x)

#ifndef CONFIG_MAX_CORE_COUNT
#define CONFIG_MAX_CORE_COUNT	16
#endif
#ifndef ESTRPIPE
#define ESTRPIPE	86
#endif
#ifndef EPROBE_DEFER
#define EPROBE_DEFER	517
#endif
struct va_format { const char *fmt; va_list *va; };
#ifndef ENOTSUPP
#define ENOTSUPP	524
#endif
#define USEC_PER_SEC	1000000L
#define USEC_PER_MSEC	1000L
#define NSEC_PER_SEC	1000000000L
#define NSEC_PER_MSEC	1000000L
#define NSEC_PER_USEC	1000L

#define MAX_ERRNO	4095
#define IS_ERR_VALUE(x)	((unsigned long)(void *)(x) >= (unsigned long)-MAX_ERRNO)
static inline void *port_err_ptr(long e) { return (void *)e; }
static inline long port_ptr_err(const void *p) { return (long)p; }
#define ERR_PTR(e)	port_err_ptr(e)
#define PTR_ERR(p)	port_ptr_err(p)
#define IS_ERR(p)	IS_ERR_VALUE((unsigned long)(p))
#define IS_ERR_OR_NULL(p)	(!(p) || IS_ERR(p))
#define ERR_CAST(p)	((void *)(p))
#define PTR_ERR_OR_ZERO(p)	(IS_ERR(p) ? (int)PTR_ERR(p) : 0)

typedef struct { unsigned int event; } pm_message_t;

typedef s64 ktime_t;
static inline ktime_t ktime_get(void) { return (s64)(mach_absolute_time() / 1000); }
static inline ktime_t ktime_get_ns(void) { return ktime_get() * 1000; }
static inline s64 ktime_to_us(ktime_t k) { return k; }
static inline s64 ktime_to_ns(ktime_t k) { return k * 1000; }
static inline ktime_t ktime_set(s64 s, unsigned long ns) { return s * 1000000 + ns / 1000; }
static inline ktime_t ktime_add_us(ktime_t k, s64 us) { return k + us; }
static inline ktime_t ktime_sub(ktime_t a, ktime_t b) { return a - b; }
static inline bool ktime_after(ktime_t a, ktime_t b) { return a > b; }
static inline int ktime_compare(ktime_t a, ktime_t b) { return a < b ? -1 : (a > b ? 1 : 0); }
#define might_sleep()		do { } while (0)
static inline int sign_extend32(u32 value, int index)
{
	u8 shift = 31 - index;

	return (int)(value << shift) >> shift;
}
static inline unsigned int hweight_long(unsigned long w) { return __builtin_popcountl(w); }
static inline unsigned int hweight8(unsigned int w) { return __builtin_popcount(w & 0xff); }
static inline unsigned int hweight32(u32 w) { return __builtin_popcount(w); }
static inline char *devm_kasprintf(struct device *dev, gfp_t g, const char *fmt, ...)
{
	char *buf = (char *)port_kmalloc(128, g);
	va_list ap;

	(void)dev;
	if (!buf)
		return NULL;
	va_start(ap, fmt);
	vsnprintf(buf, 128, fmt, ap);
	va_end(ap);
	return buf;
}
#define PLATFORM_DEVID_NONE	(-1)
#define PLATFORM_DEVID_AUTO	(-2)
static inline void iounmap(void *a) { (void)a; }
static inline void *ioremap(unsigned long o, unsigned long s) { (void)o; (void)s; return (void *)o; }
static inline void *devm_ioremap(struct device *d, unsigned long o, unsigned long s) { (void)d; return (void *)o; }
static inline void *ioremap_np(unsigned long o, unsigned long s) { (void)o; (void)s; return (void *)o; }
struct snd_sof_dev;
struct snd_pcm_substream;
static inline void enable_irq_wake(unsigned int i) { (void)i; }
static inline void disable_irq_wake(unsigned int i) { (void)i; }
#define for_each_pcm_streams(stream) for ((stream) = 0; (stream) <= 1; (stream)++)
#define for_each_dpcm_be(rtd, stream, dpcm) for ((dpcm) = NULL; (dpcm); )
#define for_each_dpcm_fe(rtd, stream, dpcm) for ((dpcm) = NULL; (dpcm); )
#define for_each_dpcm_be_rollback(rtd, stream, dpcm) for (; (dpcm); )
#define might_sleep_if(c)	do { (void)(c); } while (0)
#define might_resched()		do { } while (0)

/* kernel configuration switches used by the SOF sources */
#ifndef IS_ENABLED
#define __ARG_PLACEHOLDER_1 0,
#define __take_second_arg(__ignored, val, ...) val
#define __is_defined(x)			___is_defined(x)
#define ___is_defined(val)		____is_defined(__ARG_PLACEHOLDER_##val)
#define ____is_defined(arg1_or_junk)	__take_second_arg(arg1_or_junk 1, 0)
#define IS_ENABLED(option) __is_defined(option)
#endif
#ifndef IS_MODULE
#define IS_MODULE(o) 0
#endif
#ifndef IS_BUILTIN
#define IS_BUILTIN(o) IS_ENABLED(o)
#endif
#ifndef IS_REACHABLE
#define IS_REACHABLE(o) IS_ENABLED(o)
#endif

#define DECLARE_FLEX_ARRAY(TYPE, NAME) \
	struct { struct { } __empty_ ## NAME; TYPE NAME[]; }

/* macOS Kernel.framework 的 sys/_types/_guid_t.h 已定义同布局的
 * guid_t（16 字节联合体）。本 port 代码只把 guid_t 当不透明类型用
 * （无 .b 成员访问、无花括号初始化），macOS 已定义时直接复用，
 * 否则才补我们自己的匿名联合体定义。 */
#ifndef _KAUTH_GUID
typedef union { u8 b[16]; } guid_t;
#endif
/* sg_table 的完整定义在 linux/scatterlist.h（单条目模型，见该文件注释）；
 * 这里的旧哑结构 "int dummy" 已删——它让 memalloc.c 的 DEV_SG/非连续
 * 分配路径拿到假表后无处安放字段。 */
#include <linux/scatterlist.h>
typedef struct { int lock; } rwlock_t;
struct rw_semaphore { int dummy; };
#define spin_lock_nested(l, c)  spin_lock(l)
#define spin_lock_nested_irqsave(l, c, f) spin_lock_irqsave(l, f)
#define init_rwsem(s)           do { } while (0)
#define down_read(s)            do { } while (0)
#define up_read(s)              do { } while (0)
#define down_write(s)           do { } while (0)
#define up_write(s)             do { } while (0)
#define DECLARE_RWSEM(n)        struct rw_semaphore n
#define rwlock_init(l)          do { (l)->lock = 0; } while (0)
#define read_lock(l)            do { } while (0)
#define read_unlock(l)          do { } while (0)
#define write_lock(l)           do { } while (0)
#define write_unlock(l)         do { } while (0)
#define read_lock_irqsave(l, f) do { (void)(f); } while (0)
#define read_unlock_irqrestore(l, f) do { (void)(f); } while (0)
#define write_lock_irqsave(l, f) do { (void)(f); } while (0)
#define write_unlock_irqrestore(l, f) do { (void)(f); } while (0)
typedef unsigned int __poll_t;
struct xarray { void *xa_head; };
#define xa_init(x)		do { (x)->xa_head = NULL; } while (0)
#define xa_destroy(x)		do { } while (0)
#define xa_load(x, i)		((void *)NULL)
#define xa_erase(x, i)		((void *)NULL)
#define xa_for_each(x, i, e)	for ((i) = 0, (e) = NULL; (e); )
#define xa_alloc(x, id, e, l, f) (-1)
struct ida { int dummy; };
struct ida_bitmap { int dummy; };
struct idr { int dummy; };
#define ida_init(i)		do { } while (0)
#define ida_destroy(i)		do { } while (0)
#define ida_alloc(i, f)		(-1)
#define ida_free(i, id)		do { } while (0)
#define idr_init(i)		do { } while (0)
#define idr_destroy(i)		do { } while (0)
#define idr_alloc(i, p, s, e, f) (-1)
#define idr_remove(i, id)	do { } while (0)
#define idr_find(i, id)		((void *)NULL)
#define idr_for_each_entry(i, e, id) for ((e) = NULL; (e); )
#define ida_alloc_max(i, m, f)	(-1)

/* byte order conversion: x86 is little endian */
#define le16_to_cpu(x)		((u16)(x))
#define le32_to_cpu(x)		((u32)(x))
#define le64_to_cpu(x)		((u64)(x))
#define cpu_to_le16(x)		((u16)(x))
#define cpu_to_le32(x)		((u32)(x))
#define cpu_to_le64(x)		((u64)(x))
#define be16_to_cpu(x)		((u16)__builtin_bswap16((u16)(x)))
#define be32_to_cpu(x)		((u32)__builtin_bswap32((u32)(x)))
#define cpu_to_be16(x)		((u16)__builtin_bswap16((u16)(x)))
#define cpu_to_be32(x)		((u32)__builtin_bswap32((u32)(x)))

/*
 * Linux 6.x cleanup-based locking macros.  The guard statement takes the lock
 * argument as a trailing parenthesised expression, so it must expand to a
 * statement that swallows it.  The IPC paths run on a single work-loop thread
 * here, so guarding without locking is safe; a real lock would need RAII,
 * which C cannot express at macro level.
 */
#define guard(kind)		if (0)
#define scoped_guard(kind, args...)	if (1)

#define KBUILD_MODNAME		"sof"
#define DRV_NAME		"sof"

static inline void get_device(void *dev) { (void)dev; }
static inline void put_device(void *dev) { (void)dev; }
static inline int device_property_read_u32(void *dev, const char *name, u32 *val)
{
	(void)dev; (void)name; (void)val;
	return -ENODEV;
}

/* 与 read_u32 同语义：本移植层没有 firmware property 数据源，一律报告缺失 */
static inline int device_property_read_u8(void *dev, const char *name, u8 *val)
{
	(void)dev; (void)name; (void)val;
	return -ENODEV;
}
static inline int device_property_read_u16(void *dev, const char *name, u16 *val)
{
	(void)dev; (void)name; (void)val;
	return -ENODEV;
}
static inline int device_property_read_u64(void *dev, const char *name, u64 *val)
{
	(void)dev; (void)name; (void)val;
	return -ENODEV;
}
/* 数组属性：本移植层无 property 数据源，一律报告缺失 */
static inline int device_property_read_u32_array(void *dev, const char *name,
						 u32 *val, size_t n)
{
	(void)dev; (void)name; (void)val; (void)n;
	return -ENODEV;
}
static inline int device_property_read_string_array(void *dev, const char *name,
						    const char **val, size_t n)
{
	(void)dev; (void)name; (void)val; (void)n;
	return -ENODEV;
}
/* device_property_read_bool 在 linux/property.h 定义，勿在此重复 */

/* reference counting used by a few subsystems, no-ops here */
struct kref {
	atomic_t refcount;
};
#define kref_init(k)		atomic_set(&(k)->refcount, 1)
#define kref_get(k)		atomic_inc(&(k)->refcount)
/* 注意：port 的 atomic_dec 是 void，不能写成 `if (atomic_dec(...) == 0)` */
#define kref_put(k, f)						\
	do {							\
		int _rc = atomic_read(&(k)->refcount);		\
		if (_rc <= 1) {				\
			atomic_set(&(k)->refcount, 0);		\
			f(k);					\
		} else {					\
			atomic_dec(&(k)->refcount);		\
		}						\
	} while (0)
#define kref_read(k)		atomic_read(&(k)->refcount)

/* unaligned access helpers */
static inline void put_unaligned_le32(u32 val, void *p) { memcpy(p, &val, 4); }
static inline u32 get_unaligned_le32(const void *p)
{
	u32 v;

	memcpy(&v, p, 4);
	return v;
}
static inline void put_unaligned_le16(u16 val, void *p) { memcpy(p, &val, 2); }
static inline u16 get_unaligned_le16(const void *p)
{
	u16 v;

	memcpy(&v, p, 2);
	return v;
}
#define put_unaligned_le64(v, p) memcpy((p), &(u64){(v)}, 8)
#define get_unaligned_le64(p) ({ u64 __v; memcpy(&__v, (p), 8); __v; })

static inline unsigned int gcd(unsigned int a, unsigned int b)
{
	while (b) {
		unsigned int t = b;

		b = a % b;
		a = t;
	}
	return a;
}

#ifdef __cplusplus
}
#endif


#ifndef __PORT_STR_CHOICES_DEFINED
#define __PORT_STR_CHOICES_DEFINED
static inline const char *str_enable_disable(bool v) { return v ? "enable" : "disable"; }
static inline const char *str_enabled_disabled(bool v) { return v ? "enabled" : "disabled"; }
static inline const char *str_on_off(bool v) { return v ? "on" : "off"; }
static inline const char *str_yes_no(bool v) { return v ? "yes" : "no"; }
#endif
#ifndef __PORT_KERNEL_HELPERS__
#define __PORT_KERNEL_HELPERS__
#define msecs_to_jiffies(m)		((unsigned long)(m))
static inline long schedule_timeout_uninterruptible(long t) { (void)t; return 0; }
#define dev_vdbg(dev, fmt, ...)		do { } while (0)
static inline const char *kstrdup_const(const char *s, gfp_t f) { return port_kstrdup(s, f); }
static inline void kfree_const(const void *p) { port_kfree(p); }
static inline void *krealloc(const void *p, size_t n, gfp_t f)
{
	void *np = port_kmalloc(n, f);

	if (np && p) {
		/* 旧块可能小于 n：只拷贝 min(旧大小, 新大小) */
		size_t old = port_ksize(p);

		memcpy(np, p, old < n ? old : n);
	}
	if (p)
		port_kfree(p);
	return np;
}
static inline int match_string(const char *const *array, size_t n, const char *s)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (array[i] && strcmp(array[i], s) == 0)
			return i;
	return -EINVAL;
}
#define list_for_each_entry_from(pos, head, member)			\
	for (; &(pos)->member != (head); (pos) = list_next_entry(pos, member))
#endif

#ifndef CONFIG_SND_SOC_TOPOLOGY
#define CONFIG_SND_SOC_TOPOLOGY 1
#endif
#ifndef CONFIG_SND_SOC
#define CONFIG_SND_SOC 1
#endif
#include <linux/bitops.h>
#include <linux/spinlock.h>
#include <linux/cleanup.h>

static inline int port_mutex_trylock(struct mutex *m) { mutex_lock(m); return 1; }
static inline int port_mutex_lock_interruptible(struct mutex *m) { mutex_lock(m); return 0; }

/* scope guard classes (manual implementation, independent of cleanup.h) */
typedef struct { struct mutex *lock; } class_mutex_t;
static inline class_mutex_t class_mutex_constructor(struct mutex *l) { class_mutex_t t = { .lock = l }; mutex_lock(l); return t; }
static inline void class_mutex_destructor(class_mutex_t *t) { mutex_unlock(t->lock); }
static inline void *class_mutex_lock_ptr(class_mutex_t *t) { return t->lock; }
static inline int class_mutex_lock_err(class_mutex_t *t) { (void)t; return 0; }
static const bool class_mutex_is_conditional = false;

typedef struct { spinlock_t *lock; } class_spinlock_t;
static inline class_spinlock_t class_spinlock_constructor(spinlock_t *l) { class_spinlock_t t = { .lock = l }; spin_lock(l); return t; }
static inline void class_spinlock_destructor(class_spinlock_t *t) { spin_unlock(t->lock); }
static inline void *class_spinlock_lock_ptr(class_spinlock_t *t) { return t->lock; }
static inline int class_spinlock_lock_err(class_spinlock_t *t) { (void)t; return 0; }
static const bool class_spinlock_is_conditional = false;

typedef struct { spinlock_t *lock; } class_spinlock_irq_t;
static inline class_spinlock_irq_t class_spinlock_irq_constructor(spinlock_t *l) { class_spinlock_irq_t t = { .lock = l }; spin_lock_irq(l); return t; }
static inline void class_spinlock_irq_destructor(class_spinlock_irq_t *t) { spin_unlock_irq(t->lock); }
static inline void *class_spinlock_irq_lock_ptr(class_spinlock_irq_t *t) { return t->lock; }
static inline int class_spinlock_irq_lock_err(class_spinlock_irq_t *t) { (void)t; return 0; }
static const bool class_spinlock_irq_is_conditional = false;

typedef struct { spinlock_t *lock; unsigned long flags; } class_spinlock_irqsave_t;
static inline class_spinlock_irqsave_t class_spinlock_irqsave_constructor(spinlock_t *l)
{ class_spinlock_irqsave_t t = { .lock = l }; spin_lock_irqsave(l, t.flags); return t; }
static inline void class_spinlock_irqsave_destructor(class_spinlock_irqsave_t *t) { spin_unlock_irqrestore(t->lock, t->flags); }
static inline void *class_spinlock_irqsave_lock_ptr(class_spinlock_irqsave_t *t) { return t->lock; }
static inline int class_spinlock_irqsave_lock_err(class_spinlock_irqsave_t *t) { (void)t; return 0; }
static const bool class_spinlock_irqsave_is_conditional = false;

/*
 * runtime PM scope guard（上游 pm_runtime.h 的 DEFINE_GUARD_PROP
 * pm_runtime_active_auto）：本移植层设备常驻 active，构造/析构均 no-op，
 * active 恒真使作用域内 runtime 状态检查通过。
 */
typedef struct { struct device *dev; bool active; } class_pm_runtime_active_auto_t;
static inline class_pm_runtime_active_auto_t
class_pm_runtime_active_auto_constructor(struct device *dev)
{ class_pm_runtime_active_auto_t t = { .dev = dev, .active = true }; return t; }
static inline void class_pm_runtime_active_auto_destructor(class_pm_runtime_active_auto_t *t)
{ (void)t; }
static inline void *class_pm_runtime_active_auto_lock_ptr(class_pm_runtime_active_auto_t *t)
{ return t->dev; }
static inline int class_pm_runtime_active_auto_lock_err(class_pm_runtime_active_auto_t *t)
{ (void)t; return 0; }
static const bool class_pm_runtime_active_auto_is_conditional = false;

#undef no_free_ptr
#undef return_ptr
#define no_free_ptr(p) ({ __typeof__(p) __p = (p); (p) = NULL; __p; })
#define return_ptr(p) return no_free_ptr(p)

/* fs.h 依赖本文件前面定义的 __poll_t 等类型，必须在 guard 内、类型定义
 * 完整之后引入；放在 guard 外会导致 err.h→kernel.h 循环包含时主 body 被
 * guard 挡掉、fs.h 却提前解析而找不到 __poll_t。
 *
 * 注意：下面的全部尾块（_PORT_KERNEL_EXTRA2 … _PORT_KERNEL_MEM2）以及
 * 最后的 #endif 之前不再关闭主 guard——早先 #endif 位于尾块之前，导致
 * err.h→kernel.h 循环进入时主 body 被 guard 挡掉、尾块却继续执行，
 * 而尾块依赖的 ERR_PTR 等宏在主 body 后面才定义（circular-include 时
 * 第二次进入根本走不到），报 "call to undeclared function 'ERR_PTR'"。
 * 现在整套内容都在主 guard 内，二次进入整体被挡掉。 */
#include <linux/fs.h>

#ifndef _PORT_KERNEL_EXTRA2
#define _PORT_KERNEL_EXTRA2
#define dump_stack()            do { } while (0)
#define printk_ratelimit()      (1)
#define SINGLE_DEPTH_NESTING    1
#define spin_lock_irqsave_nested(l, f, c) spin_lock_irqsave(l, f)
#endif

#ifndef _PORT_KERNEL_PCM_EXTRA
#define _PORT_KERNEL_PCM_EXTRA
#ifndef EBADFD
#define EBADFD                  77
#endif
static inline int get_user(int dst, const void *src) { (void)src; return dst; }
static inline int put_user(int v, void *dst) { (void)dst; return v; }
static inline int atomic_inc_unless_negative(int *a) { if (*a >= 0) { (*a)++; return 1; } return 0; }
static inline int spin_trylock(void *l) { (void)l; return 1; }
static inline int dma_can_mmap(struct device *d) { (void)d; return 0; }
#endif

#ifndef _PORT_KERNEL_WAITQ
#define _PORT_KERNEL_WAITQ
#ifndef SIGIO
#define SIGIO                   29
#endif
#ifndef POLL_IN
#define POLL_IN                 0x0001
#endif
typedef struct wait_queue_entry { int dummy; } wait_queue_entry_t;
static inline void init_waitqueue_entry(wait_queue_entry_t *w, void *t) { (void)w; (void)t; }
static inline void add_wait_queue(void *h, wait_queue_entry_t *w) { (void)h; (void)w; }
static inline void remove_wait_queue(void *h, wait_queue_entry_t *w) { (void)h; (void)w; }
static inline void kill_fasync(void *f, int s, int b) { (void)f; (void)s; (void)b; }
#endif

#ifndef _PORT_KERNEL_PCM3
#define _PORT_KERNEL_PCM3
/*
 * memdup_array_user：macOS 无 user 内存语义，显式返回 ERR_PTR(-ENOMEM)
 * 而不是 NULL——上游调用方（pcm_native.c 的 readv/writev）判 IS_ERR()，
 * NULL 会被当成合法指针继续解引用。
 * ⚠️ 注意：这会让 readv/writev 控制路径恒失败——端口本就不用它们
 * （IOAudio 走自己的环形缓冲），失败即正确行为。
 */
static inline void *memdup_array_user(const void *src, unsigned long n,
				      unsigned long size)
{
	(void)src; (void)n; (void)size;
	return ERR_PTR(-ENOMEM);
}
static inline void *memdup_user(const void *src, unsigned long n) { (void)src; (void)n; return 0; }
/* debugfs filter write 专用（macOS 上 debugfs 空壳、fops 永不触发），
 * 与 memdup_array_user 同语义：显式 ERR 而非 NULL。 */
static inline void *memdup_user_nul(const void *src, unsigned long n)
{
	(void)src; (void)n;
	return ERR_PTR(-ENOMEM);
}
/* dtrace host_offset 的并发更新（ipc3-dtrace.c sof_dtrace_set_host_offset），
 * 用 GCC 内建 CAS 实现真语义；p 为 u32* 等标量指针。 */
#define cmpxchg(p, old, new) \
	((__typeof__(*(p)))__sync_val_compare_and_swap((p), (old), (new)))
/* 上游语义：v <= 0 时原子减一返回真；v > 0 时不改返回假。
 * pcm runtime.buffer_accessing：0 空闲，-1 被 hw_params/prepare 锁定，
 * >0 表示正在 r/w（pcm_lib 的原子读路径）。此前写反导致 hw_params
 * 释放锁后计数变 +1，紧接着 prepare 的 snd_pcm_buffer_access_lock
 * 失败返回 -EBUSY(-16)。 */
static inline int atomic_dec_unless_positive(int *a) { if (!a || *a > 0) return 0; (*a)--; return 1; }
static inline int cpu_latency_qos_request_active(void *r) { (void)r; return 0; }
static inline void cpu_latency_qos_add_request(void *r, int v) { (void)r; (void)v; }
static inline void cpu_latency_qos_remove_request(void *r) { (void)r; }
static inline void put_pid(void *p) { (void)p; }
static inline void *get_pid(void *p) { return p; }
static inline void *task_pid(void *t) { return t; }
#ifndef current
#define current ((void *)0)
#endif
/* 按上游 asm-generic/ioctl.h 编码：dir<<30 | size<<16 | type<<8 | nr。
 * 旧版宏忽略 size 字段，SNDRV_PCM_IOCTL_* 大量互撞（duplicate case），
 * 而且与上游 ioctl 号不一致。 */
#define _IOC_NONE	0U
#define _IOC_WRITE	1U
#define _IOC_READ	2U
#define _IOC(dir, type, nr, size) \
	(((dir) << 30) | ((unsigned int)(size) << 16) | ((type) << 8) | (nr))
#define _IO(type, nr)		_IOC(_IOC_NONE, (type), (nr), 0)
#define _IOR(type, nr, size)	_IOC(_IOC_READ, (type), (nr), sizeof(size))
#define _IOW(type, nr, size)	_IOC(_IOC_WRITE, (type), (nr), sizeof(size))
#define _IOWR(type, nr, size)	_IOC(_IOC_READ | _IOC_WRITE, (type), (nr), sizeof(size))
#define _IOC_DIR(cmd)		(((cmd) >> 30) & 0xf)
#define _IOC_TYPE(cmd)		(((cmd) >> 8) & 0xff)
#define _IOC_NR(cmd)		((cmd) & 0xff)
#define _IOC_SIZE(cmd)		(((cmd) >> 16) & 0x3fff)
#endif

#ifndef _PORT_KERNEL_SCHED
#define _PORT_KERNEL_SCHED
#define TASK_RUNNING            0
#define TASK_UNINTERRUPTIBLE    2
#define TASK_INTERRUPTIBLE      1
#define MAX_SCHEDULE_TIMEOUT    (~0L)
#ifndef ERESTARTSYS
#define ERESTARTSYS             512
#endif
static inline void set_current_state(int s) { (void)s; }
static inline int signal_pending(void *t) { (void)t; return 0; }
static inline long schedule_timeout(long t) { (void)t; return 0; }
static inline void schedule(void) { }
#endif
#ifndef O_NONBLOCK
#define O_NONBLOCK 0x0004
#endif

#ifndef _PORT_KERNEL_PMEXTRA
#define _PORT_KERNEL_PMEXTRA
#ifndef ENOIOCTLCMD
#define ENOIOCTLCMD             515
#endif
#ifndef O_APPEND
#define O_APPEND                0x0008
#endif
/*
 * 上游 linux/pm.h 的 dev_pm_ops 初始化宏。注意每段都以逗号结尾——
 * sof_pci_pm 这类连续两个宏拼一个初始化器的写法才能成立；旧版写成
 * "{ }" 会直接语法错误（{ { } { } }）。
 * 端口不注册真实 PM（见 pm.h 的一堆空操作），这些字段留着只是让
 * dev_pm_ops 结构体正确成形、供 .pm 指针传递。
 */
#define SET_SYSTEM_SLEEP_PM_OPS(suspend_fn, resume_fn)	\
	.suspend = suspend_fn,				\
	.resume = resume_fn,				\
	.freeze = suspend_fn,				\
	.thaw = resume_fn,				\
	.poweroff = suspend_fn,				\
	.restore = resume_fn,

#define SET_LATE_SYSTEM_SLEEP_PM_OPS(suspend_fn, resume_fn)	\
	.suspend_late = suspend_fn,				\
	.resume_early = resume_fn,				\
	.freeze_late = suspend_fn,				\
	.thaw_early = resume_fn,				\
	.poweroff_late = suspend_fn,				\
	.restore_early = resume_fn,

#define SET_NOIRQ_SYSTEM_SLEEP_PM_OPS(suspend_fn, resume_fn)	\
	.suspend_noirq = suspend_fn,				\
	.resume_noirq = resume_fn,				\
	.freeze_noirq = suspend_fn,				\
	.thaw_noirq = resume_fn,				\
	.poweroff_noirq = suspend_fn,				\
	.restore_noirq = resume_fn,

#define SET_RUNTIME_PM_OPS(suspend_fn, resume_fn, idle_fn)	\
	.runtime_suspend = suspend_fn,			\
	.runtime_resume = resume_fn,			\
	.runtime_idle = idle_fn,
/*
 * 上游 alloc_pages_exact/free_pages_exact：页对齐的临时内存（snd_pcm 的
 * runtime->status / runtime->control 页）。此前是 return 0 的空桩——原生
 * snd_pcm_open_substream→snd_pcm_attach_substream 会在这里直接 -ENOMEM。
 * 端口用通用 kzalloc/kfree 实现（调用方大小已 PAGE_ALIGN）。
 */
#define alloc_pages_exact(size, flags)	port_kzalloc((size), (flags))
#define free_pages_exact(addr, size)	do { (void)(size); port_kfree(addr); } while (0)
#endif
#ifndef _PORT_KERNEL_PAGE
#define _PORT_KERNEL_PAGE
#define __GFP_NORETRY   0
#define __GFP_NOWARN    0
/* 上游 gfp.h：RETRY_MAYFAIL 与 RETRY 同义（不许 OOM-killer 出手、
 * 尽力分配）。端口分配器无 OOM 语义，与 NORETRY 同为 0。 */
#define __GFP_RETRY_MAYFAIL	0
static inline int get_order(unsigned long size) { int o = 0; size--; while (size) { size >>= 1; o++; } return o / 12; }
static inline struct page *virt_to_page(void *addr) { return (struct page *)0; }
static inline unsigned long page_to_phys(struct page *p) { (void)p; return 0; }
static inline void *page_address(struct page *p) { (void)p; return 0; }
#endif
#ifndef _PORT_KERNEL_VM
#define _PORT_KERNEL_VM
#define ALIGN_DOWN(x, a) ((x) & ~((typeof(x))(a) - 1))
static inline int remap_pfn_range(struct vm_area_struct *v, unsigned long a, unsigned long p, unsigned long s, void *pg)
{ (void)v; (void)a; (void)p; (void)s; (void)pg; return 0; }
static inline int remap_vmalloc_range(struct vm_area_struct *v, void *p, unsigned long o)
{ (void)v; (void)p; (void)o; return 0; }
static inline struct page *vmalloc_to_page(void *p) { (void)p; return 0; }
/* MMIO 拷贝必须真实逐字节执行：sof_mailbox_read/sof_block_read（IPC rx、
 * fw_ready 读取、固件 trace）全走这条路——空壳会让 rx_msg 读到的消息头
 * 全 0（"The received message size is invalid"），2026-12-19 实测卡死
 * 整条 boot 链的元凶。 */
static inline void memcpy_fromio(void *d, const void *s, unsigned long n) { volatile unsigned char *dd = (volatile unsigned char *)d; const volatile unsigned char *ss = (const volatile unsigned char *)s; while (n--) *dd++ = *ss++; }
#endif
#ifndef _PORT_KERNEL_IO
#define _PORT_KERNEL_IO
static inline unsigned int ioread32(const void *a) { return *(const volatile unsigned int *)a; }
static inline unsigned short ioread16(const void *a) { return *(const volatile unsigned short *)a; }
static inline unsigned char ioread8(const void *a) { return *(const volatile unsigned char *)a; }
static inline void iowrite32(unsigned int v, void *a) { *(volatile unsigned int *)a = v; }
static inline void iowrite16(unsigned short v, void *a) { *(volatile unsigned short *)a = v; }
static inline void iowrite8(unsigned char v, void *a) { *(volatile unsigned char *)a = v; }
static inline void memcpy_toio(void *d, const void *s, unsigned long n) { volatile unsigned char *dd = (volatile unsigned char *)d; const unsigned char *ss = (const unsigned char *)s; while (n--) *dd++ = *ss++; }
static inline void __iowrite32_copy(void *d, const void *s, unsigned int n) { volatile unsigned int *dd = (volatile unsigned int *)d; const unsigned int *ss = (const unsigned int *)s; while (n--) *dd++ = *ss++; }
#endif
#ifndef _PORT_KERNEL_EPOLL
#define _PORT_KERNEL_EPOLL
#define EPOLLIN         0x0001
#define EPOLLPRI        0x0002
#define EPOLLOUT        0x0004
#define EPOLLERR        0x0008
#define EPOLLHUP        0x0010
#define EPOLLRDNORM     0x0040
#define EPOLLWRNORM     0x0100
/* 上游 eventpoll.h：NVAL（fd 已关闭/未注册），init.c 的
 * snd_disconnect_poll 返回 EPOLLERR|EPOLLNVAL */
#define EPOLLNVAL       0x0020
#endif
#ifndef cpu_relax
#define cpu_relax() do { } while (0)
#endif
#ifndef _PORT_KERNEL_WAITQ2
#define _PORT_KERNEL_WAITQ2
static inline int waitqueue_active(void *h) { (void)h; return 0; }
/*
 * wait_event_lock_irq：上游语义是"持锁睡到 condition 成立"。
 * 端口无可睡眠等待原语（单线程 IOKit 模型，port_wait_poll 只做空闲
 * 轮询）：condition 成立即放行；不成立时不能自旋死等，直接放行并
 * 打一次性日志——调用方（init.c 的 snd_card_disconnect_sync）只求
 * 一个"没有卡死的释放路径"。
 * ⚠️ 注意：这与上游的"保证 list 为空"语义不同，属已知降级。
 */
#define wait_event_lock_irq(wq_head, condition, lock)			\
	do {								\
		if (condition)					\
			break;					\
		port_log("wait_event_lock_irq: condition not met, proceeding"); \
		break;						\
	} while (0)
/*
 * 上游 wait.h：wait_event_cmd(wq, cond, cmd1, cmd2)——睡到 cond 成立，
 * 睡前执行 cmd1、睡后执行 cmd2。端口无可睡眠等待原语（端口 PM 全空
 * 操作，电源状态不会变），condition 不成立时执行一次 cmd1 后放行。
 * init.c 的 snd_power_ref_and_wait 即此用法：此时多半已在 D0，压根
 * 不会走到这里。
 * ⚠️ 注意：cmd2 不会执行（语义降级），目前惟一的调用点用不到它。
 */
#define wait_event_cmd(wq_head, condition, cmd1, cmd2)			\
	do {								\
		if (condition)					\
			break;					\
		cmd1;						\
	} while (0)
static inline void init_wait_entry(wait_queue_entry_t *w, int f) { (void)w; (void)f; }
static inline int prepare_to_wait(void *h, wait_queue_entry_t *w, int s) { (void)h; (void)w; (void)s; return 0; }
static inline void finish_wait(void *h, wait_queue_entry_t *w) { (void)h; (void)w; }
#endif
#ifndef cond_resched
#define cond_resched() do { } while (0)
#endif
#ifndef _PORT_KERNEL_CTL
#define _PORT_KERNEL_CTL
static inline void memset32(void *dst, unsigned int v, unsigned long n) { unsigned int *d = (unsigned int *)dst; while (n--) *d++ = v; }
static inline int pid_vnr(void *p) { (void)p; return 0; }
#define downgrade_write(s) do { } while (0)
#define lockdep_assert_held_write(l) do { (void)(l); } while (0)
#define lockdep_assert_held(l) do { (void)(l); } while (0)
#endif
#ifndef _PORT_KERNEL_MEM2
#define _PORT_KERNEL_MEM2
static inline void *vmemdup_user(const void *s, unsigned long n) { (void)s; (void)n; return 0; }
static inline int request_module(const char *f, ...) { (void)f; return 0; }
#endif
#ifndef _PORT_KERNEL_WORKQ2
#define _PORT_KERNEL_WORKQ2
/* workqueue 面：struct work_struct / schedule_work 已在本文件上文定义 */
#define DEFINE_SPINLOCK(name)		static spinlock_t name
#define DECLARE_WORK(n, f)					\
	struct work_struct n = { .func = (f), .data = &(n) }
/* 文件标志：fs.h 的 FASYNC 语义在 macOS 无对应物，取上游数值即可 */
#define FASYNC			02000
/*
 * TODO(未实现)：macOS 无 SIGIO / fasync 机制。
 * ⚠️ 空指针风险：调用方（sound/core/misc.c 的 snd_fasync_helper）自己对
 * fasyncp 判空后传入；这里不写回 *p、不动调用方状态，返回 0 仅表示
 * "登记成功、不会有异步信号发出"。
 */
static inline int fasync_helper(int fd, struct file *f, int on,
				struct fasync_struct **p)
{
	(void)fd; (void)f; (void)on;
	if (p)
		(void)p;	/* 不改写 *p，保持调用方已初始化的状态 */
	return 0;
}
#endif
#endif /* __PORT_LINUX_KERNEL_H__ */
