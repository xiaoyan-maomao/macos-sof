#ifndef __PORT_SDW_H__
#define __PORT_SDW_H__
#include "../kernel.h"
#define SDW_DISCO_LINK_ID_MASK	0x000000000000000fULL
#define SDW_VERSION_MASK	0x00000000000000f0ULL
#define SDW_UNIQUE_ID_MASK	0x0000ffff00000000ULL
#define SDW_MFG_ID_MASK		0x00ff000000000000ULL
#define SDW_PART_ID_MASK	0xff00000000000000ULL
#define SDW_DISCO_LINK_ID(a)	((a) & 0xf)
#define SDW_VERSION(a)		(((a) >> 4) & 0xf)
#define SDW_MFG_ID(a)		(((a) >> 48) & 0xff)
#define SDW_UNIQUE_ID(a)	(((a) >> 32) & 0xffff)
#define SDW_PART_ID(a)		(((a) >> 56) & 0xff)
struct sdw_bus { unsigned int link_id; };
struct sdw_slave_id {
	u32 mfg_id;
	u16 part_id;
	u8 class_id;
	u8 sdw_version;
	u16 unique_id;
};
struct sdw_slave {
	struct sdw_slave_id id;
	struct device dev;
	struct sdw_bus *bus;
};
struct sdw_peripherals {
	int num_peripherals;
	struct sdw_slave *array[];
};

#endif
