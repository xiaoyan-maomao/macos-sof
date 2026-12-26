#ifndef __PORT_LINUX_I2C_H__
#define __PORT_LINUX_I2C_H__
#include "kernel.h"
#include "device.h"
#include "mod_devicetable.h"
/*
 * 上游 i2c.h -> device.h -> acpi.h 的包含链决定 CONFIG_ACPI 在 codec 驱动
 * （es8326 等）里已定义，acpi_match_table 才存在；port 侧复刻这条链。
 */
#include "acpi.h"

struct i2c_client {
	unsigned short addr;
	char name[20];
	struct device dev;
	int irq;
	void *adapter;
};
struct i2c_device_id { char name[20]; unsigned long driver_data; };
struct i2c_driver {
	int (*probe)(struct i2c_client *);
	void (*remove)(struct i2c_client *);
	void (*shutdown)(struct i2c_client *);
	struct device_driver driver;
	const struct i2c_device_id *id_table;
	const struct acpi_device_id *acpi_match_table;
};
static inline void *i2c_get_clientdata(const struct i2c_client *c) { return c ? c->dev.driver_data : NULL; }
static inline void i2c_set_clientdata(struct i2c_client *c, void *d) { if (c) c->dev.driver_data = d; }
/*
 * 上游语义 container_of(dev, struct i2c_client, dev)。本移植层唯一 client
 * （port_es8336_client）是静态嵌入分配，dev 指针必然指向嵌入成员，偏移
 * 计算安全；dev 为 NULL 时返回 NULL。
 */
static inline struct i2c_client *to_i2c_client(const struct device *dev)
{
	return dev ? container_of(dev, struct i2c_client, dev) : NULL;
}

/*
 * 上游语义：优先 I2C id_table、其次 ACPI match 的 driver_data。
 * 本移植层没有 ACPI HID 匹配能力，无法替驱动判定芯片型号：id_table
 * 无非零 driver_data 时返回 0，由调用方按上游约定判定失败——比猜一个
 * 型号（可能配错时钟参数）更安全。实际型号选择依赖未来 ACPI HID 接入。
 */
static inline const void *i2c_get_match_data(const struct i2c_client *c)
{
	const struct i2c_driver *drv;

	if (!c || !c->dev.driver)
		return NULL;
	drv = (const struct i2c_driver *)c->dev.driver;
	if (drv->id_table && drv->id_table[0].name[0] &&
	    drv->id_table[0].driver_data)
		return (const void *)(uintptr_t)drv->id_table[0].driver_data;
	return NULL;
}
int i2c_add_driver(struct i2c_driver *d);
void i2c_del_driver(struct i2c_driver *d);
/* 取回已注册的 i2c driver，供 machine driver 手工 probe 编解码器 */
struct i2c_driver *port_i2c_driver(void);
static inline int i2c_transfer(void *a, void *m, int n) { (void)a; (void)m; (void)n; return -ENODEV; }

/* adapter 能力位（上游 include/linux/i2c.h），本总线支持字节/字节数据传输 */
#define I2C_FUNC_I2C			0x00000001
#define I2C_FUNC_SMBUS_BYTE		0x00020000
#define I2C_FUNC_SMBUS_BYTE_DATA	0x00040000
#define I2C_FUNC_SMBUS_WORD_DATA	0x00080000

static inline unsigned int i2c_get_functionality(void *a) { (void)a; return I2C_FUNC_I2C | I2C_FUNC_SMBUS_BYTE | I2C_FUNC_SMBUS_BYTE_DATA | I2C_FUNC_SMBUS_WORD_DATA; }
static inline int i2c_check_functionality(void *a, unsigned int f)
{
	return (i2c_get_functionality(a) & f) == f;
}

/*
 * SMBus 单字节/字节/字访问：直接走通用 DesignWare 传输（地址即 client）。
 * 供未使用 regmap 的驱动（如诊断路径）调用；本总线无 SMBus quick。
 */
extern int port_i2c_reg_write(unsigned addr, unsigned reg_bytes,
			      unsigned val_bytes, unsigned reg, unsigned val);
extern int port_i2c_reg_read(unsigned addr, unsigned reg_bytes,
			     unsigned val_bytes, unsigned reg, unsigned *val);

static inline int i2c_smbus_read_byte_data(struct i2c_client *c, unsigned char reg)
{
	unsigned int v = 0;

	if (!c)
		return -EINVAL;
	if (port_i2c_reg_read(c->addr, 1, 1, reg, &v) < 0)
		return -EIO;
	return (int)v;
}

static inline int i2c_smbus_write_byte_data(struct i2c_client *c, unsigned char reg, unsigned char val)
{
	if (!c)
		return -EINVAL;
	return port_i2c_reg_write(c->addr, 1, 1, reg, val);
}

static inline int i2c_smbus_read_word_swapped(struct i2c_client *c, unsigned char reg)
{
	unsigned int v = 0;

	if (!c)
		return -EINVAL;
	if (port_i2c_reg_read(c->addr, 1, 2, reg, &v) < 0)
		return -EIO;
	/* SMBus word 是小端，通用传输按大端组帧，这里交换 */
	return (int)(((v & 0xff) << 8) | ((v >> 8) & 0xff));
}

static inline int i2c_smbus_write_word_swapped(struct i2c_client *c, unsigned char reg, unsigned short val)
{
	unsigned short swapped = (unsigned short)(((val & 0xff) << 8) | ((val >> 8) & 0xff));

	if (!c)
		return -EINVAL;
	return port_i2c_reg_write(c->addr, 1, 2, reg, swapped);
}
#endif
