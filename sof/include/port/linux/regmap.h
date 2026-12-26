/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * regmap shim：服务所有 I2C 编解码器（原只为 ES8316 的 8/8 位设计，
 * 现按 regmap_config 的 reg_bits/val_bits 通用组帧，与上游 regmap-i2c
 * 的大端字节序一致）。真正的寄存器访问由 src/port/regmap_port.c 经
 * sof_iokit.cpp 的通用 DesignWare I2C 传输（port_i2c_reg_*）下发，
 * 目标地址取各 codec 自己的 i2c_client->addr。
 */
#ifndef __PORT_LINUX_REGMAP_H__
#define __PORT_LINUX_REGMAP_H__
#include "kernel.h"

struct device;
struct i2c_client;
struct regmap_bus;

/* 缓存类型（上游 include/linux/regmap.h 的值） */
#define REGCACHE_NONE		0
#define REGCACHE_FLAT		1
#define REGCACHE_RBTREE		2
#define REGCACHE_LZO		3
#define REGCACHE_MAPLE		4

/*
 * 上游字段按需收录（codec 驱动全部用 designated initializer，
 * 顺序无关；保持与上游同名，新字段按上游相对次序插入）。
 */
struct regmap_config {
	const char *name;
	int reg_bits;
	int pad_bits;
	int val_bits;
	bool use_single_read;
	bool use_single_write;
	unsigned int max_register;
	bool (*volatile_reg)(struct device *dev, unsigned int reg);
	bool (*readable_reg)(struct device *dev, unsigned int reg);
	bool (*writeable_reg)(struct device *dev, unsigned int reg);
	bool (*precious_reg)(struct device *dev, unsigned int reg);
	unsigned int num_reg_defaults;
	const struct reg_default *reg_defaults;
	const struct regmap_range_cfg *ranges;
	unsigned int num_ranges;
	unsigned int reg_stride;
	bool disable_locking;
	int cache_type;
	bool can_multi_write;
	/*
	 * 上游 regmap_config 的 reg_read/reg_write 钩子（hdac_regmap.c
	 * 用 designated initializer 设置 hda_reg_read/hda_reg_write）。
	 * 端口 regmap 是 I2C 直连实现，不读这两个钩子；字段保留只为
	 * 让上游配置正常编译。
	 */
	int (*reg_read)(void *context, unsigned int reg, unsigned int *val);
	int (*reg_write)(void *context, unsigned int reg, unsigned int val);
};

/* 上游 include/linux/regmap.h（逐字对应） */
struct reg_default {
	unsigned int reg;
	unsigned int def;
};

struct reg_sequence {
	unsigned int reg;
	unsigned int def;
	unsigned int delay_us;
	unsigned int read;
};

/* 上游 regmap_range_cfg（rt5651 等分页寄存器编解码器使用） */
struct regmap_range_cfg {
	const char *name;
	unsigned int range_min;
	unsigned int range_max;
	unsigned int selector_reg;
	unsigned int selector_mask;
	unsigned int selector_shift;
	unsigned int window_start;
	unsigned int window_len;
	unsigned int num_ranges;
};

struct regmap {
	struct i2c_client *client;
	const struct regmap_config *cfg;
};

struct regmap *devm_regmap_init_i2c(struct i2c_client *client,
				    const struct regmap_config *cfg);
int regmap_read(struct regmap *map, unsigned int reg, unsigned int *val);
int regmap_write(struct regmap *map, unsigned int reg, unsigned int val);
int regmap_update_bits(struct regmap *map, unsigned int reg,
		       unsigned int mask, unsigned int val);
int regmap_update_bits_check(struct regmap *map, unsigned int reg,
			     unsigned int mask, unsigned int val, bool *changed);
int regmap_update_bits_check_async(struct regmap *map, unsigned int reg,
				   unsigned int mask, unsigned int val, bool *changed);
int regmap_bulk_read(struct regmap *map, unsigned int reg, void *val, size_t count);
int regmap_bulk_write(struct regmap *map, unsigned int reg, const void *val, size_t count);
int regmap_multi_reg_write(struct regmap *map,
			   const struct reg_sequence *seq, int num);
int regmap_write_bits(struct regmap *map, unsigned int reg,
		      unsigned int mask, unsigned int val);
int regcache_sync_region(struct regmap *map, unsigned int min,
			 unsigned int max);
int regmap_reinit_cache(struct regmap *map, const struct regmap_config *cfg);
struct device *regmap_get_device(struct regmap *map);
struct regmap *dev_get_regmap(struct device *dev, const char *name);
void regmap_exit(struct regmap *map);
int regcache_sync(struct regmap *map);
void regcache_mark_dirty(struct regmap *map);
void regcache_cache_only(struct regmap *map, bool on);
int regcache_cache_bypass(struct regmap *map, bool on);
int regcache_drop_region(struct regmap *map, unsigned int min, unsigned int max);
/*
 * regmap_init()：hdac_regmap.c 用它给自己的 HDA 寄存器造 regmap。
 * 端口 HDA 寄存器不经 I2C（hdac_regmap_raw 那条路），此处只造壳不接线，
 * 返回 NULL —— 调用方 hdac_regmap_init 会 IS_ERR 判空返回 -ENODEV。
 * ⚠️ 注意：这会让 snd_hdac_regmap_init 失败并拒绝 HDA codec 注册！
 * 若后续 HDA 通行需要走通，应在这里给 hdac 场景造一个"直写寄存器"
 * 的 regmap 实现（reg_read/reg_write 指向 BAR 读写）。TODO(未实现)。
 */
struct regmap *regmap_init(struct device *dev, const struct regmap_bus *bus,
			   void *bus_context, const struct regmap_config *cfg);
bool regcache_reg_cached(struct regmap *map, unsigned int reg);

static inline void regmap_async_complete(struct regmap *m) { (void)m; }
static inline struct regmap *devm_regmap_init_mmio(struct device *d, void *base, const struct regmap_config *cfg) { (void)d; (void)base; (void)cfg; return NULL; }
static inline int regmap_raw_write(struct regmap *m, unsigned int r, const void *v, size_t n) { (void)m; (void)r; (void)v; (void)n; return -ENODEV; }
static inline int regmap_raw_read(struct regmap *m, unsigned int r, void *v, size_t n) { (void)m; (void)r; (void)v; (void)n; return -ENODEV; }
static inline int regmap_parse_val(struct regmap *m, const void *b, unsigned int *v) { (void)m; (void)b; (void)v; return 0; }
static inline unsigned int regmap_get_val_bytes(struct regmap *m) { (void)m; return 4; }
static inline int regmap_register_patch(struct regmap *m, const struct reg_sequence *s, int n) { (void)m; (void)s; (void)n; return -ENODEV; }
static inline bool regmap_check_range(struct regmap *m, unsigned int r) { (void)m; (void)r; return true; }

/* 上游初始化表项宏（include/linux/regmap.h） */
#define REG_SEQ0(_reg, _def)	{ .reg = _reg, .def = _def }
#define REG_SEQ(_reg, _def, _delay_us)	{ .reg = _reg, .def = _def, .delay_us = _delay_us }
#define _REG_SEQ0(_reg, _def)	{ .range_min = _reg, .range_max = _def }

/*
 * 轮询宏：与上游语义一致（读一次失败即返回；cond 满足即返回；
 * 超时返回 -ETIMEDOUT）。sleep_us 映射为 usleep_range，timeout_us
 * 逐轮递减（-1 表示无限等待）。
 */
#define regmap_read_poll_timeout(map, addr, val, cond, sleep_us, timeout_us) \
({ \
	int __ret = 0; \
	unsigned int __poll_us = (sleep_us); \
	unsigned long __timeout = (timeout_us); \
	\
	__ret = regmap_read((map), (addr), &(val)); \
	while (!__ret && !(cond)) { \
		if (!__timeout) { \
			__ret = -ETIMEDOUT; \
			break; \
		} \
		if (__poll_us) \
			usleep_range(__poll_us, __poll_us * 2); \
		if (__timeout != (unsigned long)-1) \
			__timeout -= min_t(unsigned long, __poll_us * 2, __timeout); \
		__ret = regmap_read((map), (addr), &(val)); \
	} \
	__ret < 0 ? __ret : 0; \
})

#endif
