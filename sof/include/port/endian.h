#ifndef _PORT_ENDIAN_H
#define _PORT_ENDIAN_H
#define __LITTLE_ENDIAN 1234
#define __BIG_ENDIAN 4321
#define __BYTE_ORDER __LITTLE_ENDIAN
#define __cpu_to_le32(x) ((unsigned int)(x))
#define __le32_to_cpu(x) ((unsigned int)(x))
#define __cpu_to_le16(x) ((unsigned short)(x))
#define __le16_to_cpu(x) ((unsigned short)(x))
#endif
