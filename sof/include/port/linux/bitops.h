#ifndef __PORT_LINUX_BITOPS_H__
#define __PORT_LINUX_BITOPS_H__
#include "kernel.h"
#define BITS_TO_LONGS(n)	(((n) + 63) / 64)
#define BIT_WORD(nr)	((nr) / 64)
#define BIT_MASK(nr)	(1UL << ((nr) % 64))
#define DECLARE_BITMAP(name, bits) unsigned long name[BITS_TO_LONGS(bits)]
static inline void set_bit(long nr, volatile unsigned long *addr) { __sync_fetch_and_or(addr + (nr / 64), 1UL << (nr % 64)); }
static inline void clear_bit(long nr, volatile unsigned long *addr) { __sync_fetch_and_and(addr + (nr / 64), ~(1UL << (nr % 64))); }
static inline void change_bit(long nr, volatile unsigned long *addr) { __sync_fetch_and_xor(addr + (nr / 64), 1UL << (nr % 64)); }
static inline int test_bit(long nr, const volatile unsigned long *addr) { return (addr[nr / 64] >> (nr % 64)) & 1; }
static inline int test_and_set_bit(long nr, volatile unsigned long *addr) { return (__sync_fetch_and_or(addr + (nr / 64), 1UL << (nr % 64)) >> (nr % 64)) & 1; }
static inline int test_and_clear_bit(long nr, volatile unsigned long *addr) { return (__sync_fetch_and_and(addr + (nr / 64), ~(1UL << (nr % 64))) >> (nr % 64)) & 1; }
static inline unsigned long find_first_bit(const unsigned long *addr, unsigned long size)
{
	unsigned long i;
	for (i = 0; i < size; i++)
		if (test_bit(i, addr))
			return i;
	return size;
}
static inline unsigned long find_next_bit(const unsigned long *addr, unsigned long size, unsigned long offset)
{
	unsigned long i;
	for (i = offset; i < size; i++)
		if (test_bit(i, addr))
			return i;
	return size;
}
#define for_each_set_bit(bit, addr, size) \
	for ((bit) = 0; (bit) < (size); (bit)++) if (test_bit((bit), (addr)))
#define for_each_clear_bit(bit, addr, size) \
	for ((bit) = 0; (bit) < (size); (bit)++) if (!test_bit((bit), (addr)))
#define bitmap_zero(d, n)	memset((d), 0, BITS_TO_LONGS(n) * 8)
#define bitmap_set(d, s, n)	do { long __i; for (__i = (s); __i < (s) + (n); __i++) set_bit(__i, (d)); } while (0)
#define bitmap_clear(d, s, n)	do { long __i; for (__i = (s); __i < (s) + (n); __i++) clear_bit(__i, (d)); } while (0)
#define bitmap_weight(d, n)	0
#define bitmap_empty(d, n)	1
#define bitmap_fill(d, n)	memset((d), 0xff, BITS_TO_LONGS(n) * 8)
#endif
