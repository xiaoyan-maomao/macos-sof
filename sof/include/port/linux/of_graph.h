#ifndef __PORT_LINUX_OF_GRAPH_H__
#define __PORT_LINUX_OF_GRAPH_H__
#include "of.h"
#define for_each_endpoint_of_node(np, ep) for ((ep) = NULL; (ep); )
static inline struct device_node *of_graph_get_next_endpoint(const struct device_node *p, struct device_node *prev) { (void)p; (void)prev; return NULL; }
static inline struct device_node *of_graph_get_port_by_id(struct device_node *n, u32 id) { (void)n; (void)id; return NULL; }
static inline struct device_node *of_graph_get_remote_port_parent(const struct device_node *n) { (void)n; return NULL; }
static inline struct device_node *of_graph_get_port_parent(const struct device_node *n) { (void)n; return NULL; }

#endif
