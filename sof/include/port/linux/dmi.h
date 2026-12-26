/* SPDX-License-Identifier: BSD-3-Clause */
/* Linux DMI API shim.  No SMBIOS table is read on this port, so every match
 * reports "no match" and the ported driver keeps its default tables. */
#ifndef __PORT_LINUX_DMI_H__
#define __PORT_LINUX_DMI_H__

#include "kernel.h"

enum dmi_field {
	DMI_NONE,
	DMI_BIOS_VENDOR, DMI_BIOS_VERSION, DMI_BIOS_DATE, DMI_BIOS_RELEASE,
	DMI_EC_FIRMWARE_RELEASE, DMI_SYS_VENDOR, DMI_PRODUCT_NAME,
	DMI_PRODUCT_VERSION, DMI_PRODUCT_SERIAL, DMI_PRODUCT_UUID,
	DMI_PRODUCT_SKU, DMI_PRODUCT_FAMILY, DMI_BOARD_VENDOR,
	DMI_BOARD_NAME, DMI_BOARD_VERSION, DMI_BOARD_SERIAL,
	DMI_BOARD_ASSET_TAG, DMI_CHASSIS_VENDOR, DMI_CHASSIS_TYPE,
	DMI_CHASSIS_VERSION, DMI_CHASSIS_SERIAL, DMI_CHASSIS_ASSET_TAG,
	DMI_STRING_MAX,
};

#define DMI_OEM_STRING		0x7f
/* aliases kept for the small number of users of the old shim */
#define DMI_SYS_VENDOR_FIELD	DMI_SYS_VENDOR
#define DMI_PRODUCT_NAME_FIELD	DMI_PRODUCT_NAME

struct dmi_strmatch {
	unsigned char slot;
	const char *substr;
};

struct dmi_system_id {
	int (*callback)(const struct dmi_system_id *id);
	const char *ident;
	struct dmi_strmatch matches[4];
	const void *driver_data;
};

#define DMI_MATCH(a, b)	{ .slot = (a), .substr = (b) }

static inline int dmi_check_system(const struct dmi_system_id *list)
{
	(void)list;
	return 0;
}

static inline const struct dmi_system_id *
dmi_first_match(const struct dmi_system_id *list)
{
	(void)list;
	return NULL;
}

static inline bool dmi_match(enum dmi_field f, const char *s)
{
	(void)f;
	(void)s;
	return false;
}

static inline const char *dmi_get_system_info(int field)
{
	(void)field;
	return NULL;
}

#endif
