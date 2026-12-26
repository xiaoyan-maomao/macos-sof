#ifndef __PORT_LINUX_CLK_H__
#define __PORT_LINUX_CLK_H__
#include "kernel.h"
struct clk;
static inline struct clk *devm_clk_get(struct device *d, const char *id) { (void)d; (void)id; return NULL; }
static inline struct clk *devm_clk_get_optional(struct device *d, const char *id) { (void)d; (void)id; return NULL; }
static inline struct clk *clk_get(struct device *d, const char *id) { (void)d; (void)id; return NULL; }
static inline void clk_put(struct clk *c) { (void)c; }
static inline int clk_prepare_enable(struct clk *c) { (void)c; return 0; }
static inline void clk_disable_unprepare(struct clk *c) { (void)c; }
static inline int clk_set_rate(struct clk *c, unsigned long r) { (void)c; (void)r; return 0; }
static inline unsigned long clk_get_rate(struct clk *c) { (void)c; return 0; }
static inline bool clk_is_match(const struct clk *a, const struct clk *b) { return a == b; }
static inline long clk_round_rate(struct clk *c, unsigned long r) { (void)c; return (long)r; }
static inline const char *__clk_get_name(const struct clk *c) { return c ? "clk" : NULL; }
#endif
