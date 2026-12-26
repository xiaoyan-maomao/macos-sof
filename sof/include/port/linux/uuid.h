#ifndef __PORT_LINUX_UUID_H__
#define __PORT_LINUX_UUID_H__
#include "kernel.h"
#define UUID_SIZE	16
#define UUID_INIT(a, b, c, d0, d1, d2, d3, d4, d5, d6, d7) \
	{ { (u8)((a) >> 24), (u8)((a) >> 16), (u8)((a) >> 8), (u8)(a), \
	    (u8)((b) >> 8), (u8)(b), (u8)((c) >> 8), (u8)(c), \
	    d0, d1, d2, d3, d4, d5, d6, d7 } }

#define GUID_INIT(a, b, c, d0, d1, d2, d3, d4, d5, d6, d7) \
	UUID_INIT(a, b, c, d0, d1, d2, d3, d4, d5, d6, d7)
static inline bool guid_is_null(const guid_t *g)
{
	static const guid_t z;
	return memcmp(g, &z, sizeof(*g)) == 0;
}
static inline int guid_equal(const guid_t *a, const guid_t *b) { return memcmp(a, b, 16) == 0; }
static inline void guid_copy(guid_t *d, const guid_t *s) { memcpy(d, s, 16); }
static inline void import_guid(guid_t *d, const void *s) { memcpy(d, s, 16); }
static inline void export_guid(void *d, const guid_t *s) { memcpy(d, s, 16); }
static inline guid_t *guid_null(void) { static guid_t z; return &z; }
#endif
