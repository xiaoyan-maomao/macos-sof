#ifndef _PORT_LINUX_FS_H
#define _PORT_LINUX_FS_H
#include <linux/types.h>

struct file_operations;
struct file { int dummy;
	const struct file_operations *f_op;
	void *private_data;
	unsigned int f_flags;
	long long f_pos; };
struct inode { int dummy;
	unsigned int i_mode;
	void *i_private;	/* debugfs fops 用（macOS 上 inert，仅可编译） */
};
/* 与 6.14 上游 fs.h:65 一致：文件作用域前申明。否则成员类型里的
 * struct poll_table_struct * / struct vm_area_struct * 会把 tag 声明进
 * struct file_operations 内部作用域，与 poll.h 等处的文件作用域定义成为
 * 两个不同类型（clang 报 -Wvisibility 且函数指针赋值判不兼容）。 */
struct poll_table_struct;
struct vm_area_struct;
/* read_iter/write_iter 的 iter 参数：同样必须在文件作用域前申明，
 * 否则会像 poll_table_struct 一样被关进 struct file_operations 内部
 * 作用域，与 linux/uio.h 的定义成为两个类型（函数指针赋值判不兼容）。 */
struct iov_iter;
/* 上游 struct kiocb：readv/writev 路径只经 ki_filp 找回 file。
 * 必须定义在 struct file_operations 之前——成员类型里的 struct kiocb *
 * 若在此时首次出现，tag 会被关进结构体内部作用域（-Wvisibility），
 * 与这里的定义成为两个类型。 */
struct kiocb {
	struct file *ki_filp;
};
struct file_operations {
	struct module *owner;
	ssize_t (*read)(struct file *, char *buf, unsigned long n, long long *pos);
	ssize_t (*write)(struct file *, const char *buf, unsigned long n, long long *pos);
	/* 6.14：read_iter/write_iter（kiocb + iov_iter），与上游同序 */
	ssize_t (*read_iter)(struct kiocb *, struct iov_iter *);
	ssize_t (*write_iter)(struct kiocb *, struct iov_iter *);
	long long (*llseek)(struct file *, long long, int);
	/* 与 6.14 上游 linux/fs.h 一致：poll 返回 __poll_t */
	__poll_t (*poll)(struct file *, struct poll_table_struct *);
	int (*mmap)(struct file *, struct vm_area_struct *);
	int (*open)(struct inode *, struct file *);
	int (*release)(struct inode *, struct file *);
	int (*fasync)(int, struct file *, int);
	long (*unlocked_ioctl)(struct file *, unsigned int, unsigned long);
	long (*compat_ioctl)(struct file *, unsigned int, unsigned long);
	/* 上游：file_operations.get_unmapped_area（pcm_native 用） */
	unsigned long (*get_unmapped_area)(struct file *, unsigned long,
					   unsigned long, unsigned long,
					   unsigned long);
};
struct dentry { int dummy; };
struct path { int dummy; };
/* 上游签名：iminor/imajor 取 const struct inode *（sound/core/pcm_native.c
 * 的 is_pcm_file()/open 路径就这样调）。端口无次设备号概念，恒 0。 */
static inline unsigned int iminor(const struct inode *inode) { (void)inode; return 0; }
static inline unsigned int imajor(const struct inode *inode) { (void)inode; return 0; }
static inline unsigned int MKDEV(int major, int minor) { return (major << 20) | minor; }
static inline struct file_operations *fops_get(struct file_operations *f) { return f; }
/* 上游 fs.h：与 fops_get 相对。端口引用计数由 IOAudio 家族持有，no-op。 */
static inline void fops_put(struct file_operations *fops) { (void)fops; }
static inline void replace_fops(struct file *file, struct file_operations *f) { (void)file; (void)f; }
static inline long long noop_llseek(struct file *file, long long off, int orig) { (void)file; (void)off; (void)orig; return 0; }
static inline struct inode *file_inode(struct file *f) { return (struct inode *)(void *)f; }
/*
 * chardev 注册：macOS 没有字符设备号/user space 设备节点（ALSA 的
 * 控制节点由 IOAudio 家族替代），sound/core/sound.c 的 alsa_sound_init()
 * 只求一个"注册成功"让后续流程继续。major 原样返回（caller 传 0 时得到
 * 0——sound.c 里 snd_major 就是它自己 module_param 里的值，不从我们
 * 这里取）。
 * TODO(未实现)：无 snd 控制节点。
 */
static inline int register_chrdev(unsigned int major, const char *name,
				  const struct file_operations *fops)
{
	(void)major; (void)name; (void)fops;
	return 0;	/* 0 = 成功，非负即非错误 */
}
static inline void unregister_chrdev(unsigned int major, const char *name)
{
	(void)major; (void)name;
}
static inline int nonseekable_open(struct inode *inode, struct file *filp)
{
	(void)inode; (void)filp;	/* macOS 无 llseek 概念，恒不可 seek */
	return 0;
}
/* 上游 fs/libfs.c 的 debugfs fops 默认 open：把 inode->i_private 挂到 file。
 * macOS 上 debugfs 本体是空壳（文件永不打开），仅供 ipc3-dtrace.c 可编译。 */
static inline int simple_open(struct inode *inode, struct file *filp)
{
	if (inode && filp)
		filp->private_data = inode->i_private;
	return 0;
}
static inline long long default_llseek(struct file *file, long long off,
				       int orig)
{
	(void)file; (void)off; (void)orig;
	return 0;	/* macOS 恒不可 seek，与 noop_llseek 同语义 */
}
/* fd cleanup class（CLASS(fd, f)(fd) 用的 struct fd）在 linux/file.h，
 * 与上游分文件方式一致；fs.h 只提供 file/kiocb 面。 */
#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif
#endif
