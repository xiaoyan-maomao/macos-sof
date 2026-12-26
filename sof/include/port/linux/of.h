#ifndef __PORT_LINUX_OF_H__
#define __PORT_LINUX_OF_H__
#include "kernel.h"
#include "mod_devicetable.h"
/* 编解码器驱动里的设备树匹配表需要编译 */
#ifndef CONFIG_OF
#define CONFIG_OF 1
#endif
struct device_node;
struct of_phandle_args {
	struct device_node *np;
	int args_count;
	u32 args[16];
};
static inline bool of_device_is_compatible(const struct device_node *n, const char *c) { (void)n; (void)c; return false; }
static inline const struct of_device_id *of_match_device(const struct of_device_id *m, const struct device *d) { (void)m; (void)d; return NULL; }
static inline int of_property_read_u32(const struct device_node *n, const char *p, u32 *v) { (void)n; (void)p; (void)v; return -ENODEV; }
static inline int of_property_read_u32_index(const struct device_node *n, const char *p, u32 i, u32 *v) { (void)n; (void)p; (void)i; (void)v; return -ENODEV; }
static inline int of_property_read_string(const struct device_node *n, const char *p, const char **s) { (void)n; (void)p; (void)s; return -ENODEV; }
static inline int of_property_read_string_index(const struct device_node *n, const char *p, int i, const char **s) { (void)n; (void)p; (void)i; (void)s; return -ENODEV; }
static inline int of_property_match_string(const struct device_node *n, const char *p, const char *s) { (void)n; (void)p; (void)s; return -ENODEV; }
static inline int of_property_count_strings(const struct device_node *n, const char *p) { (void)n; (void)p; return -ENODEV; }
static inline struct device_node *of_get_child_by_name(const struct device_node *n, const char *name) { (void)n; (void)name; return NULL; }
static inline struct device_node *of_get_parent(const struct device_node *n) { (void)n; return NULL; }
static inline void of_node_put(struct device_node *n) { (void)n; }
static inline const char *of_node_full_name(const struct device_node *n) { (void)n; return NULL; }
static inline bool of_node_name_eq(const struct device_node *n, const char *name) { (void)n; (void)name; return false; }
#define for_each_child_of_node(parent, child) for ((child) = NULL; (child); )
#define for_each_available_child_of_node(parent, child) for ((child) = NULL; (child); )
static inline struct device_node *of_find_node_by_name(struct device_node *from, const char *name) { (void)from; (void)name; return NULL; }
static inline struct device_node *of_find_compatible_node(struct device_node *from, const char *type, const char *compat) { (void)from; (void)type; (void)compat; return NULL; }
static inline bool of_property_present(const struct device_node *n, const char *p) { (void)n; (void)p; return false; }
static inline bool of_property_read_bool(const struct device_node *n, const char *p) { (void)n; (void)p; return false; }
static inline int of_property_read_string_array(const struct device_node *n, const char *p, const char **s, size_t c) { (void)n; (void)p; (void)s; (void)c; return -ENODEV; }
static inline const void *of_get_property(const struct device_node *n, const char *p, int *l) { (void)n; (void)p; (void)l; return NULL; }
static inline struct device_node *of_parse_phandle(const struct device_node *n, const char *p, int i) { (void)n; (void)p; (void)i; return NULL; }
static inline int of_parse_phandle_with_args(const struct device_node *n, const char *p, const char *c, int i, struct of_phandle_args *o) { (void)n; (void)p; (void)c; (void)i; (void)o; return -ENODEV; }
static inline int of_count_phandle_with_args(const struct device_node *n, const char *p, const char *c) { (void)n; (void)p; (void)c; return -ENODEV; }
#define of_match_ptr(x)	(x)

/*
 * 上游 of.h：macOS 无设备树，root compatible 恒不匹配。
 * alsa/core.c 的 machine 匹配循环靠它走查表——不匹配即返回 NULL，
 * 由调用方回落到 ACPI 路径（本机器的实际匹配路径），不会误配。
 */
static inline int of_machine_is_compatible(const char *compat)
{
	(void)compat;
	return 0;
}

#endif
