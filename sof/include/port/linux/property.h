#ifndef __PORT_LINUX_PROPERTY_H__
#define __PORT_LINUX_PROPERTY_H__
#include "kernel.h"
struct fwnode_handle;
struct software_node;
#define PROPERTY_ENTRY_BOOL(n)		((const struct property_entry){ .name = (n), .type = DEV_PROP_U8, .value.val8 = 1 })
static inline struct software_node *to_software_node(const struct fwnode_handle *f) { (void)f; return NULL; }
static inline struct fwnode_handle *fwnode_create_software_node(const struct property_entry *p, const struct fwnode_handle *parent) { (void)p; (void)parent; return NULL; }
static inline void fwnode_handle_put(struct fwnode_handle *f) { (void)f; }
static inline int device_add_software_node(struct device *d, const struct software_node *n) { (void)d; (void)n; return 0; }
static inline void device_remove_software_node(struct device *d) { (void)d; }
struct property_entry { const char *name; int type; unsigned int length; union { u8 val8; u16 val16; u32 val32; u64 val64; const char *str; const void *ptr; } value; };
enum { DEV_PROP_U8, DEV_PROP_U16, DEV_PROP_U32, DEV_PROP_U64, DEV_PROP_STRING, DEV_PROP_REF };
#define PROPERTY_ENTRY_U32(n, v)	((const struct property_entry){ .name = (n), .type = DEV_PROP_U32, .value.val32 = (v) })
#define PROPERTY_ENTRY_U64(n, v)	((const struct property_entry){ .name = (n), .type = DEV_PROP_U64, .value.val64 = (v) })
#define PROPERTY_ENTRY_STRING(n, v)	((const struct property_entry){ .name = (n), .type = DEV_PROP_STRING, .value.str = (v) })
static inline int device_add_properties(struct device *d, const struct property_entry *p) { (void)d; (void)p; return 0; }
static inline void device_remove_properties(struct device *d) { (void)d; }
static inline int device_property_read_string(struct device *d, const char *n, const char **v) { (void)d; (void)n; (void)v; return -ENODEV; }
static inline bool device_property_present(struct device *d, const char *n) { (void)d; (void)n; return false; }
static inline bool device_property_read_bool(struct device *d, const char *n) { (void)d; (void)n; return false; }
/* firmware 节点属性（da7219-aad 等）：本平台无 ACPI 子节点数据源。
 * fwnode_handle_put 已在本文件上方定义（software_node 段），勿重复。 */
static inline struct fwnode_handle *device_get_named_child_node(struct device *d,
							        const char *n)
{ (void)d; (void)n; return NULL; }
static inline int fwnode_property_read_u32(const struct fwnode_handle *f,
					   const char *n, u32 *v)
{ (void)f; (void)n; (void)v; return -ENODEV; }
static inline int fwnode_property_read_string(const struct fwnode_handle *f,
					      const char *n, const char **v)
{ (void)f; (void)n; (void)v; return -ENODEV; }
#endif
