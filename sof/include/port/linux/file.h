/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * linux/file.h shim：struct fd 与 fd cleanup class，形状与上游 6.14
 * include/linux/file.h 一致（sound/core/pcm_native.c 的 CLASS(fd, f)(fd)、
 * fd_empty(f)、fd_file(f) 都按它写）。
 */
#ifndef _PORT_LINUX_FILE_H
#define _PORT_LINUX_FILE_H
#include <linux/fs.h>
#include <linux/cleanup.h>
#ifndef S_ISCHR
#define S_ISCHR(m) (((m) & 0170000) == 0020000)
#endif
#ifndef S_ISBLK
#define S_ISBLK(m) (((m) & 0170000) == 0060000)
#endif

struct fd {
	struct file *file;
	unsigned int flags;
};

/*
 * TODO(未实现)：macOS 无 fd 表。fdget 恒返回空 fd（file = NULL），
 * fd_empty() 因此恒 true。
 * ⚠️ 空指针风险：fd_file(fd) 在空 fd 上返回 NULL；上游调用方
 * （sound/core/pcm_native.c 的 snd_pcm_open/is_pcm_file）都先
 * fd_empty() 判空再用，走 user space 开 /dev/snd 的路径在 IOKit 上
 * 不存在，真走到也是明确 -EBADFD 失败，不会拿 NULL 往下跑。
 */
static inline struct fd fdget(unsigned int fd)
{
	struct fd f = { .file = NULL, .flags = 0 };

	(void)fd;
	return f;
}

static inline void fdput(struct fd fd)
{
	/* 无 fput 语义：端口 struct file 由 IOAudio 家族持有生命周期 */
	(void)fd;
}

static inline int fd_empty(const struct fd fd) { return fd.file == NULL; }

#define fd_file(fd)	((fd).file)

DEFINE_CLASS(fd, struct fd, fdput(_T), fdget(fd), unsigned int fd)

#endif /* _PORT_LINUX_FILE_H */