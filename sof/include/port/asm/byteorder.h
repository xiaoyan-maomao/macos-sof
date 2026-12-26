/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef __PORT_ASM_BYTEORDER_H__
#define __PORT_ASM_BYTEORDER_H__
#include <linux/types.h>
#ifndef __LITTLE_ENDIAN
#define __LITTLE_ENDIAN		1234
#endif
#ifndef __BIG_ENDIAN
#define __BIG_ENDIAN		4321
#endif
#ifndef __BYTE_ORDER
#define __BYTE_ORDER		__LITTLE_ENDIAN
#endif
#ifndef SNDRV_LITTLE_ENDIAN
#define SNDRV_LITTLE_ENDIAN	1
#endif
#define cpu_to_le16(x)		((__le16)(x))
#define cpu_to_le32(x)		((__le32)(x))
#define cpu_to_le64(x)		((__le64)(x))
#define le16_to_cpu(x)		((u16)(x))
#define le32_to_cpu(x)		((u32)(x))
#define le64_to_cpu(x)		((u64)(x))
#define cpu_to_be16(x)		((__be16)(x))
#define cpu_to_be32(x)		((__be32)(x))
#define cpu_to_be64(x)		((__be64)(x))
#define be16_to_cpu(x)		((u16)(x))
#define be32_to_cpu(x)		((u32)(x))
#define be64_to_cpu(x)		((u64)(x))
static inline u32 be32_to_cpup(const __be32 *p) { return (u32)*p; }
static inline u16 be16_to_cpup(const __be16 *p) { return (u16)*p; }
#endif
