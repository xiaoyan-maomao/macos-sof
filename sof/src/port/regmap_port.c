/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * regmap_port.c - 通用 regmap 与 I2C driver 注册的实现。
 *
 * 寄存器访问统一走 sof_iokit.cpp 的通用 DesignWare I2C 传输
 * （port_i2c_reg_read/write）：目标地址取各 codec 自己的
 * i2c_client->addr，寄存器/值位宽取 regmap_config（reg_bits/val_bits），
 * 字节序与上游 regmap-i2c 一致（大端）。ES8316 老路径
 * （port_es_codec_read/write，地址固定 0x10）仍供诊断使用。
 */

#include <linux/kernel.h>
#include <linux/regmap.h>
#include <linux/i2c.h>
#include <linux/device.h>

extern int port_i2c_reg_write(unsigned addr, unsigned reg_bytes,
			      unsigned val_bytes, unsigned reg, unsigned val);
extern int port_i2c_reg_read(unsigned addr, unsigned reg_bytes,
			     unsigned val_bytes, unsigned reg, unsigned *val);

/* ---- i2c driver 注册：只保存指针，等 machine driver 需要时再 probe ---- */
static struct i2c_driver *g_i2c_driver;

int i2c_add_driver(struct i2c_driver *drv)
{
	g_i2c_driver = drv;
	return 0;
}

void i2c_del_driver(struct i2c_driver *drv)
{
	if (g_i2c_driver == drv)
		g_i2c_driver = NULL;
}

struct i2c_driver *port_i2c_driver(void)
{
	return g_i2c_driver;
}

/* ---- regmap ---- */

static unsigned reg_bytes_of(const struct regmap_config *cfg)
{
	if (!cfg || cfg->reg_bits < 8 || cfg->reg_bits > 16)
		return 0;
	return (unsigned)(cfg->reg_bits / 8);
}

static unsigned val_bytes_of(const struct regmap_config *cfg)
{
	if (!cfg || cfg->val_bits < 8 || cfg->val_bits > 16)
		return 0;
	return (unsigned)(cfg->val_bits / 8);
}

struct regmap *devm_regmap_init_i2c(struct i2c_client *client,
				    const struct regmap_config *cfg)
{
	struct regmap *map;

	if (!client || !cfg)
		return NULL;
	if (!client->addr || !reg_bytes_of(cfg) || !val_bytes_of(cfg)) {
		port_log("regmap: client 0x%02x with bad bits (reg %d val %d)",
			 client->addr, cfg->reg_bits, cfg->val_bits);
		return NULL;
	}

	map = (struct regmap *)port_kzalloc(sizeof(*map), 0);
	if (!map)
		return NULL;
	map->client = client;
	map->cfg = cfg;

	/* device.devres 在本项目里是空闲字段，用作 regmap 的归属记录 */
	client->dev.devres = map;
	return map;
}

int regmap_read(struct regmap *map, unsigned int reg, unsigned int *val)
{
	if (!map || !val || !map->client)
		return -EINVAL;

	return port_i2c_reg_read(map->client->addr,
				 reg_bytes_of(map->cfg),
				 val_bytes_of(map->cfg), reg, val);
}

int regmap_write(struct regmap *map, unsigned int reg, unsigned int val)
{
	if (!map || !map->client)
		return -EINVAL;

	return port_i2c_reg_write(map->client->addr,
				  reg_bytes_of(map->cfg),
				  val_bytes_of(map->cfg), reg, val);
}

int regmap_update_bits(struct regmap *map, unsigned int reg,
		       unsigned int mask, unsigned int val)
{
	unsigned int old = 0;
	unsigned int new;
	int ret;

	ret = regmap_read(map, reg, &old);
	if (ret < 0)
		return ret;

	new = (old & ~mask) | (val & mask);
	if (new == old)
		return 0;

	return regmap_write(map, reg, new);
}

int regmap_update_bits_check(struct regmap *map, unsigned int reg,
			     unsigned int mask, unsigned int val, bool *changed)
{
	unsigned int old = 0;
	unsigned int new;
	int ret;

	ret = regmap_read(map, reg, &old);
	if (ret < 0)
		return ret;

	new = (old & ~mask) | (val & mask);
	if (changed)
		*changed = (new != old);
	if (new == old)
		return 0;

	return regmap_write(map, reg, new);
}

int regmap_update_bits_check_async(struct regmap *map, unsigned int reg,
				   unsigned int mask, unsigned int val, bool *changed)
{
	return regmap_update_bits_check(map, reg, mask, val, changed);
}

int regmap_bulk_read(struct regmap *map, unsigned int reg, void *val, size_t count)
{
	unsigned int vb = val_bytes_of(map ? map->cfg : NULL);
	u8 *buf = (u8 *)val;
	size_t i;
	int ret;

	if (!map || !val || !vb)
		return -EINVAL;

	/* 上游 bulk_read 按值宽取出，这里逐寄存器读后按值字节铺开 */
	for (i = 0; i < count; i += vb) {
		unsigned int v = 0;
		unsigned int k;

		ret = regmap_read(map, reg, &v);
		if (ret < 0)
			return ret;
		for (k = 0; k < vb && i + k < count; k++)
			buf[i + k] = (u8)(v >> (8 * (vb - 1 - k)));
		reg += 1;
	}
	return 0;
}

int regmap_bulk_write(struct regmap *map, unsigned int reg, const void *val, size_t count)
{
	unsigned int vb = val_bytes_of(map ? map->cfg : NULL);
	const u8 *buf = (const u8 *)val;
	size_t i;
	int ret;

	if (!map || !val || !vb)
		return -EINVAL;

	for (i = 0; i < count; i += vb) {
		unsigned int v = 0;
		unsigned int k;

		for (k = 0; k < vb && i + k < count; k++)
			v = (v << 8) | buf[i + k];
		ret = regmap_write(map, reg, v);
		if (ret < 0)
			return ret;
		reg += 1;
	}
	return 0;
}

/*
 * 上游 multi_reg_write：按序写入 reg_sequence，序列项可带 delay_us。
 * 本总线是单客户端独占访问（probe/apply 阶段串行），不加锁。
 */
int regmap_multi_reg_write(struct regmap *map,
			   const struct reg_sequence *seq, int num)
{
	int i;
	int ret;

	if (!map || !seq || num < 0)
		return -EINVAL;

	for (i = 0; i < num; i++) {
		if (seq[i].delay_us)
			usleep_range(seq[i].delay_us, seq[i].delay_us * 2);

		if (seq[i].read)
			continue;	/* read marker：等待类序列，无寄存器写 */

		ret = regmap_write(map, seq[i].reg, seq[i].def);
		if (ret < 0)
			return ret;
	}
	return 0;
}

struct device *regmap_get_device(struct regmap *map)
{
	if (!map || !map->client)
		return NULL;
	return &map->client->dev;
}

/*
 * 上游语义：与 update_bits 相同的掩码写入，但不做"值未变则跳过总线"的
 * 优化。本总线写代价一致，直接复用实现。
 */
int regmap_write_bits(struct regmap *map, unsigned int reg,
		      unsigned int mask, unsigned int val)
{
	return regmap_update_bits(map, reg, mask, val);
}

/*
 * TODO(未实现)：本移植层没有软件缓存，区域同步是 no-op。
 * ⚠️ 空指针/野指针风险：无（不解引用指针）。
 */
int regcache_sync_region(struct regmap *map, unsigned int min, unsigned int max)
{
	(void)map; (void)min; (void)max;
	return 0;
}

/*
 * TODO(未实现)：无软件缓存可重初始化，no-op（config 引用被替换，
 * 位宽等由 cfg 驱动的组帧参数按需生效）。
 * ⚠️ 空指针/野指针风险：map->cfg 指向调用方静态存储（上游约定），
 * 这里仅替换引用。
 */
int regmap_reinit_cache(struct regmap *map, const struct regmap_config *cfg)
{
	if (!map || !cfg)
		return -EINVAL;
	map->cfg = cfg;
	return 0;
}

struct regmap *dev_get_regmap(struct device *dev, const char *name)
{
	if (!dev)
		return NULL;
	if (name)
		return NULL;
	return (struct regmap *)dev->devres;
}

/* 资源在 kext 生命周期内不回收，保留空实现 */
void regmap_exit(struct regmap *map)
{
	(void)map;
}

int regcache_sync(struct regmap *map)
{
	(void)map;
	return 0;
}

void regcache_mark_dirty(struct regmap *map)
{
	(void)map;
}

void regcache_cache_only(struct regmap *map, bool on)
{
	(void)map;
	(void)on;
}

/*
 * TODO(未实现)：本移植层没有软件缓存，bypass 语义天然成立（所有写直达
 * 硬件）。⚠️ 空指针/野指针风险：无（不解引用任何指针）。
 */
int regcache_cache_bypass(struct regmap *map, bool on)
{
	(void)map;
	(void)on;
	return 0;
}

/*
 * TODO(未实现)：HDA 寄存器的 regmap 通道。cfg->reg_read/reg_write 由
 * 调用方提供（sound/hda/hdac_regmap.c 的 hda_reg_read/write），本端口
 * 没有 HD-audio codec（ES8336 走 I2C+I2S，不经 HD-audio 总线），因此
 * 显式返回 ERR_PTR(-ENODEV) 而不是 NULL —— NULL 会让 IS_ERR() 判空后
 * 继续拿空 regmap 跑，最终在 regmap_read 里解引用崩溃。
 * ⚠️ 空指针/野指针风险：调用方 hdac_regmap.c 已 IS_ERR 检查。
 */
struct regmap *regmap_init(struct device *dev, const struct regmap_bus *bus,
			   void *bus_context, const struct regmap_config *cfg)
{
	(void)dev; (void)bus; (void)bus_context; (void)cfg;
	return ERR_PTR(-ENODEV);
}

/*
 * regcache_reg_cached：无软件缓存（见 regcache_sync_region 等 no-op），
 * 一律返回 false —— 调用方据此决定要不要写寄存器。
 */
bool regcache_reg_cached(struct regmap *map, unsigned int reg)
{
	(void)map; (void)reg;
	return false;
}

/*
 * TODO(未实现)：无软件缓存，区域丢弃 no-op。
 * ⚠️ 空指针/野指针风险：无（不解引用指针）。
 */
int regcache_drop_region(struct regmap *map, unsigned int min, unsigned int max)
{
	(void)map; (void)min; (void)max;
	return 0;
}
