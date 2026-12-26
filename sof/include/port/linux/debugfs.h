#ifndef __PORT_LINUX_DEBUGFS_H__
#include <linux/fs.h>
#define __PORT_LINUX_DEBUGFS_H__
#include "kernel.h"
#define debugfs_create_dir(n, p)	((struct dentry *)NULL)
#define debugfs_create_file(n, m, p, d, f)	((struct dentry *)NULL)
#define debugfs_create_bool(n, m, p, v)		((struct dentry *)NULL)
#define debugfs_create_u32(n, m, p, v)		((struct dentry *)NULL)
#define debugfs_create_x32(n, m, p, v)		((struct dentry *)NULL)
#define debugfs_remove(d)			do { } while (0)
#define debugfs_remove_recursive(d)		do { } while (0)
#endif
