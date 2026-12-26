#ifndef __PORT_LINUX_MOD_DEVICETABLE_H__
#define __PORT_LINUX_MOD_DEVICETABLE_H__
#include "kernel.h"
#ifndef __PORT_OF_DEVICE_ID_DEFINED
#define __PORT_OF_DEVICE_ID_DEFINED
struct of_device_id {
	char name[32];
	char type[32];
	char compatible[128];
	const void *data;
};
#endif
struct platform_device_id {
	char name[20];
	unsigned long driver_data;
};
struct acpi_device_id {
	char id[16];
	unsigned long driver_data;
};
/* 与上游 include/linux/mod_devicetable.h 一致（sound/hda/hda_bus_type.c
 * 的解引用需要完整定义；port/sound/hdaudio.h 只做前申明）。 */
struct hda_device_id {
	__u32 vendor_id;
	__u32 rev_id;
	__u8 api_version;
	const char *name;
	unsigned long driver_data;
};
#endif
