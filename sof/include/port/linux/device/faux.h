#ifndef __PORT_LINUX_DEVICE_FAUX_H__
#define __PORT_LINUX_DEVICE_FAUX_H__
#include "../kernel.h"
#include "../device.h"
struct faux_device;
struct faux_device_ops {
	int (*probe)(struct faux_device *fdev);
	void (*remove)(struct faux_device *fdev);
};
struct faux_device {
	struct device dev;
	const struct faux_device_ops *ops;
	const char *name;
};
struct faux_device *faux_device_create(const char *n, struct device *p,
				       const struct faux_device_ops *ops);
struct faux_device *faux_device_create_with_groups(const char *n, struct device *p,
						   const struct faux_device_ops *ops,
						   const struct attribute_group **g);
void faux_device_destroy(struct faux_device *f);
#endif
