#ifndef _PORT_LINUX_UIO_H
#define _PORT_LINUX_UIO_H
#include <linux/types.h>
/* 最小 iov_iter 桩（macOS 不用内核 iter 接口）。
 * nr_segs 字段保留：readv/writev 路径（sound/core/pcm_native.c）会读。 */
struct iov_iter { int dummy; unsigned long nr_segs; };
/* macOS SDK（sys/socket.h → sys/_types/_iovec_t.h）可能已定义 struct iovec，
 * 其成员布局与本定义兼容（void *iov_base; size_t iov_len），
 * 直接复用 macOS 的定义，避免重定义错误。 */
#ifndef _STRUCT_IOVEC
struct iovec { void *iov_base; unsigned long iov_len; };
#endif
static inline unsigned long iov_iter_count(const struct iov_iter *i) { (void)i; return 0; }
static inline int copy_from_iter(void *dst, unsigned long n, struct iov_iter *i) { (void)dst; (void)n; (void)i; return 0; }
static inline int copy_to_iter(const void *src, unsigned long n, struct iov_iter *i) { (void)src; (void)n; (void)i; return 0; }
struct kvec { void *iov_base; unsigned long iov_len; };
#define ITER_SOURCE 1
#define ITER_DEST 0
static inline void iov_iter_kvec(struct iov_iter *i, int d, const struct kvec *k, unsigned long n, unsigned long c)
{ (void)i; (void)d; (void)k; (void)n; (void)c; }
static inline int import_ubuf(struct iov_iter *i, int d, void *buf, unsigned long n) { (void)i; (void)d; (void)buf; (void)n; return 0; }
/*
 * user_backed_iter 恒 false：端口无 user iter。pcm_native.c 的 readv/
 * writev 路径靠它在解引用 iter_iov() 之前返回 -EINVAL（iov 为 NULL，
 * 若继续走到 iov->iov_len 就是空指针解引用——调用顺序保证了不会）。
 * iter_iov 返回 NULL 是该契约的一部分。
 */
static inline int user_backed_iter(const struct iov_iter *i) { (void)i; return 0; }
static inline const struct iovec *iter_iov(const struct iov_iter *i) { (void)i; return NULL; }
#endif
