/* SPDX-License-Identifier: BSD-3-Clause */
/* Firmware loading: the ADL image is embedded in the kext, so "requesting"
 * a file simply hands back that buffer (see port_compat.c). */
#ifndef __PORT_LINUX_FIRMWARE_H__
#define __PORT_LINUX_FIRMWARE_H__
#include "kernel.h"
#include "device.h"
#include <linux/cleanup.h>

struct firmware {
	size_t		size;
	const u8	*data;
	void		*priv;
};

int port_request_firmware(const struct firmware **fw, const char *name, struct device *dev);
void port_release_firmware(const struct firmware *fw);
int port_request_firmware_nowait(void *module, bool uevent, const char *name,
				 struct device *dev, gfp_t gfp, void *context,
				 void (*cont)(const struct firmware *fw, void *context));

#define request_firmware(fw, name, dev)		port_request_firmware((fw), (name), (dev))
#define firmware_request_nowarn(fw, name, dev)	port_request_firmware((fw), (name), (dev))
#define release_firmware(fw)			port_release_firmware(fw)
#define request_firmware_nowait(m, u, n, d, g, c, f) \
	port_request_firmware_nowait((m), (u), (n), (d), (g), (c), (f))

DEFINE_FREE(firmware, struct firmware *, release_firmware(_T))

#endif
