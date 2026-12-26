// SPDX-License-Identifier: BSD-3-Clause
/*
 * port_gpiolib.c - Intel pinctrl GPIO (GPI0 / INTC1055) for the ES8336 machine
 * driver.
 *
 * This ports the two Linux layers the machine driver reaches through:
 *
 *   - gpiolib-acpi.c: acpi_dev_add_driver_gpios() records the driver's
 *     acpi_gpio_mapping; gpiod_get_optional() resolves a con_id to a _CRS
 *     GpioIo entry (con_id + "-gpios", ACPI_GPIO_QUIRK_ONLY_GPIOIO counts
 *     only GpioIo/GpioInt resources).
 *
 *   - pinctrl-intel.c: PADBAR/PADCFG register arithmetic and the
 *     __intel_gpio_set_direction()/intel_gpio_set() semantics.
 *
 * INTC1055 is the TGL-LP pinctrl HID (ADL-P PCH reuses that table,
 * pinctrl-tigerlake.c tgllp_soc_data).  All platform constants below are
 * decoded from acpi/DSDT.dsl of this machine, nothing is guessed:
 *
 *   - GPI0._CRS exposes four Memory32Fixed communities at
 *     SBRG+0x6E0000 / +0x6D0000 / +0x6A0000 / +0x690000.
 *   - ESSX8336._CRS returns (in order) I2cSerialBusV2, GpioIo #0, GpioIo #1,
 *     GpioInt.  Their pins come from GNUM():
 *       GpioIo #0 = GNUM(0x09080001): GGRP=8 -> GPCL[8]={0x6D0000, 21 pads,
 *                   pad_base 0x0900}, +1 -> global pin 161 = GPP_D1
 *       GpioIo #1 = GNUM(0x09080002): same group, +2 -> pin 162 = GPP_D2
 *       (GPCL[8][2]=0x0900 is a byte offset inside the community's PADCFG
 *       area; cross-checked: 0x0900 + 21*16 == 0x0A50 == GPCL[9][2], the
 *       next group, so each pad owns 16 bytes = PADCFG0..3.)
 *   - quirk 0 (this board is not in the DMI table) selects
 *     acpi_speakers_enable_gpio0: speakers-enable = GpioIo #0 = GPP_D1,
 *     and the mapping's active_low = true.
 *   - SBRG is a BIOS runtime value.  DSDT stores it inside the PNVA
 *     OperationRegion at Name (PNVB)=0x74932018; walking the Field()
 *     bitstream (2+2+2 + 28*4 + 8+4+4 + 4*4*4 + 1+4+1 bytes) puts SBRG at
 *     offset 0x9C.  The value is validated (64 KiB aligned, PCH-PCR range)
 *     before use; on any mismatch the GPIO layer reports "absent" rather
 *     than operating on a guessed address.
 */

#include <linux/kernel.h>
#include <linux/acpi.h>
#include <linux/gpio/consumer.h>

/* ---- PADCFG0 bits, pinctrl-intel.c verbatim ---- */
#define PADCFG0_GPIOTXSTATE		BIT(0)
#define PADCFG0_GPIOTXDIS		BIT(8)
#define PADCFG0_GPIORXDIS		BIT(9)
#define PADCFG0_PMODE_SHIFT		10
#define PADCFG0_PMODE_MASK		GENMASK(13, 10)
#define PADCFG0_PMODE_GPIO		0
#define PADCFG0_GPIROUTIOXAPIC		BIT(20)
#define PADCFG0_GPIROUTSCI		BIT(19)
#define PADCFG0_GPIROUTSMI		BIT(18)
#define PADCFG0_GPIROUTNMI		BIT(17)

#define PADBAR				0x00c

/* ---- DSDT facts (see file header) ---- */
#define PORT_GPIO_PNVB_PHYS		0x74932018ULL	/* Name (PNVB) */
#define PORT_GPIO_PNVB_LEN		0x371		/* Name (PNVL) */
#define PORT_GPIO_SBRG_OFF		0x9c		/* PNVA field bitstream */
#define PORT_GPIO_COMMUNITY_SIZE	0x10000

/*
 * 权威对照（linux-v7.3 drivers/pinctrl/intel/pinctrl-tigerlake.c，ADL-P
 * 复用的 TGL-LP 表）：community1 pin_base=67，GPP_D=INTEL_GPP(2,99,119,160)
 * （21 pads，GPIO base 160）。
 *   GPP_D1 = GPIO 161 = 全局 pin 100 → 社区内 pad 序 100-67 = 33
 *   GPP_D2 = GPIO 162 = 全局 pin 101 → 社区内 pad 序 34
 * padcfg 地址 = PADBAR + (全局pin - 社区pin_base) * 16 —— 用 GPIO 组内序
 * （1/2）会漏掉组前的 GPP_S(8)+GPP_H(24)+GPP_D0 共 32 个 pad，地址落到
 * GPP_S/H 区（读回 0xffffffff，写同样落错）。
 */
#define PORT_GPIO_D1_COMM_PADNO		33
#define PORT_GPIO_D2_COMM_PADNO		34

struct gpio_desc {
	volatile uint32_t *padcfg0;	/* PADCFG0 of the pad, mapped */
	bool active_low;
};

static const struct {
	uint32_t community_off;		/* SBRG + this = community MMIO */
	uint32_t padno;			/* pad index inside the community */
} port_gpio_crs_map[] = {
	{ 0x006d0000, PORT_GPIO_D1_COMM_PADNO },	/* GpioIo #0: GPP_D1, speakers-enable */
	{ 0x006d0000, PORT_GPIO_D2_COMM_PADNO },	/* GpioIo #1: GPP_D2, headphone-enable */
};

static const struct acpi_gpio_mapping *g_gpio_mapping;

/* ES8336 粘合缓存："speakers-enable" lookup 成功时保存 desc，
 * 经 port_gpio_get_speaker_gpio() 给 force_amp_on/amp_raw 复用。 */
static struct gpio_desc *g_port_speaker_gpio;

/* mapped community, keyed by its _CRS window (filled lazily) */
static struct {
	uint32_t community_off;
	volatile uint32_t *mmio;
} g_gpio_communities[2];

/* ---- SBRG ---- */

extern void *port_phys_ioremap(uint64_t phys, size_t len);
extern void port_phys_unmap(void *addr);

/* unlock 后的 PADCFGLOCK 读回值（SOF-Pos 发布；0=从未执行过 unlock） */
unsigned int g_last_lockreg_after_unlock;

static int port_gpio_read_sbrg(uint32_t *out)
{
	uint32_t sbrg;
	void *mmio;

	/*
	 * PNVA is a plain BIOS-resident data region (SystemMemory
	 * OperationRegion), not a MMIO register file; map it once and read
	 * the SBRG dword at the hand-decoded bitstream offset.
	 */
	mmio = port_phys_ioremap(PORT_GPIO_PNVB_PHYS, PORT_GPIO_PNVB_LEN);
	if (!mmio)
		return -EIO;

	sbrg = *(const volatile uint32_t *)((uint8_t *)mmio + PORT_GPIO_SBRG_OFF);
	port_phys_unmap(mmio);

	/* SBRG must look like the PCH private-register space base */
	if (!sbrg || (sbrg & 0xffff) ||
	    sbrg < 0xfc000000U || sbrg >= 0xff000000U) {
		port_log("gpio: SBRG @%llx+0x%x = %#010x looks wrong; "
			 "GPIO disabled\n",
			 PORT_GPIO_PNVB_PHYS, PORT_GPIO_SBRG_OFF, sbrg);
		return -EINVAL;
	}

	*out = sbrg;
	return 0;
}

/* ---- community / pad registers ---- */

static volatile uint32_t *port_gpio_community(uint32_t community_off)
{
	unsigned int i;
	uint32_t sbrg = 0;
	void *mmio;

	for (i = 0; i < ARRAY_SIZE(g_gpio_communities); i++) {
		if (g_gpio_communities[i].community_off == community_off)
			return g_gpio_communities[i].mmio;
		if (!g_gpio_communities[i].community_off) {
			/* free slot: remember it even before we fill it */
			if (port_gpio_read_sbrg(&sbrg))
				return NULL;

			mmio = port_phys_ioremap(sbrg + community_off,
						 PORT_GPIO_COMMUNITY_SIZE);
			if (!mmio)
				return NULL;

			g_gpio_communities[i].community_off = community_off;
			g_gpio_communities[i].mmio = mmio;
			return g_gpio_communities[i].mmio;
		}
	}

	return NULL;
}

/* PADCFG0 of a community pad; returns the mapped register, NULL on failure */
static volatile uint32_t *port_gpio_padcfg0(unsigned int padno)
{
	volatile uint32_t *community;
	uint32_t padbar;

	community = port_gpio_community(0x006d0000);
	if (!community)
		return NULL;

	if (padno >= PORT_GPIO_COMMUNITY_SIZE / 16)
		return NULL;

	/*
	 * pinctrl-intel.c：pad_base 只取 readl(regs + PADBAR) —— 硬件寄存器
	 * 里存的就是本社区 pad 配置区在窗口内的偏移。勿再把任何常量加在
	 * 这里（此前 DSDT GPCL 的 pad_base 与硬件值双加、以及用 GPIO 组内
	 * 序号当社区内 pad 序，两种错误都让地址落到别的区域读 0xffffffff）。
	 */
	padbar = readl(community + PADBAR / 4);
	if (!padbar || padbar >= PORT_GPIO_COMMUNITY_SIZE) {
		port_log("gpio: PADBAR %#010x looks wrong\n", padbar);
		return NULL;
	}

	return community + (padbar + padno * 16) / 4;
}

/* ---- pad semantics, pinctrl-intel.c verbatim ---- */

static void port_gpio_set_direction_output(volatile uint32_t *padcfg0)
{
	uint32_t value = readl(padcfg0);

	/*
	 * __intel_gpio_set_direction(value, input=false, output=true):
	 * disable RX buffer, enable TX buffer.  Clear the SCI/SMI/NMI
	 * routing like intel_gpio_set_gpio_mode() does; leave PMODE alone
	 * when the firmware already selected GPIO mode (that is exactly
	 * what intel_gpio_request_enable() does to avoid pin glitches).
	 */
	if (((value & PADCFG0_PMODE_MASK) >> PADCFG0_PMODE_SHIFT) !=
	    PADCFG0_PMODE_GPIO) {
		value &= ~PADCFG0_PMODE_MASK;
		value &= ~(PADCFG0_GPIROUTIOXAPIC | PADCFG0_GPIROUTSCI);
		value &= ~(PADCFG0_GPIROUTSMI | PADCFG0_GPIROUTNMI);
	}

	value |= PADCFG0_GPIORXDIS;
	value &= ~PADCFG0_GPIOTXDIS;
	writel(value, padcfg0);
}

static void port_gpio_write_raw(volatile uint32_t *padcfg0, int raw)
{
	/* intel_gpio_set() */
	uint32_t value = readl(padcfg0);

	if (raw)
		value |= PADCFG0_GPIOTXSTATE;
	else
		value &= ~PADCFG0_GPIOTXSTATE;
	writel(value, padcfg0);
}

static int port_gpio_read_raw(volatile uint32_t *padcfg0)
{
	/* intel_gpio_get(): GPIOTXSTATE reflects what the pad drives */
	return !!(readl(padcfg0) & PADCFG0_GPIOTXSTATE);
}

/* ---- the Linux API surface ---- */

int acpi_dev_add_driver_gpios(struct acpi_device *adev,
			      const struct acpi_gpio_mapping *map)
{
	(void)adev;	/* only ESSX8336 uses GPIOs on this machine */
	g_gpio_mapping = map;
	port_log("gpio: add_driver_gpios map=%p first=%s",
		 (const void *)map, map && map->name ? map->name : "(null)");
	return 0;
}

static struct gpio_desc *port_gpio_lookup(const char *con_id,
					  enum gpiod_flags flags)
{
	/* 分段探针：lookup 的每个返回路径都有日志，杜绝静默失败 */
	if (!g_gpio_mapping || !con_id) {
		port_log("gpio: %s lookup refused (map=%p con_id=%s)",
			 con_id ? con_id : "(null)",
			 (const void *)g_gpio_mapping,
			 con_id ? con_id : "(null)");
		return NULL;
	}
	char full[64];
	const struct acpi_gpio_mapping *m;
	struct gpio_desc *desc;
	volatile uint32_t *padcfg0;
	const struct acpi_gpio_params *p;
	unsigned int crs_idx;
	int raw;

	if (!g_gpio_mapping || !con_id)
		return NULL;

	snprintf(full, sizeof(full), "%s-gpios", con_id);
	for (m = g_gpio_mapping; m && m->name; m++) {
		if (strcmp(m->name, full) || !m->size || !m->data)
			continue;

		p = &m->data[0];

		/*
		 * ACPI_GPIO_QUIRK_ONLY_GPIOIO: crs_entry_index counts only
		 * the GpioIo/GpioInt entries of _CRS, so index 0 is the
		 * first GpioIo.  line_index picks a pin inside the pin
		 * list; every GpioIo here has a single pin.
		 */
		crs_idx = (unsigned int)p->crs_entry_index;
		if (p->line_index != 0 || crs_idx >= ARRAY_SIZE(port_gpio_crs_map)) {
			port_log("gpio: %s: bad params (line=%u crs=%u)",
				 full, (unsigned int)p->line_index, crs_idx);
			return NULL;
		}

		padcfg0 = port_gpio_padcfg0(port_gpio_crs_map[crs_idx].padno);
		if (!padcfg0) {
			port_log("gpio: %s: cannot map PADCFG0 (padno=%u)",
				 full, port_gpio_crs_map[crs_idx].padno);
			return NULL;
		}

		desc = kzalloc(sizeof(*desc), GFP_KERNEL);
		if (!desc)
			return NULL;
		desc->padcfg0 = padcfg0;
		desc->active_low = p->active_low;

		port_log("gpio: %s -> community pad %u (GPP_D%u, %s), dir out, padcfg0=%#010x",
			 full, port_gpio_crs_map[crs_idx].padno,
			 port_gpio_crs_map[crs_idx].padno - 32,
			 desc->active_low ? "active low" : "active high",
			 readl(padcfg0));

		if (flags == GPIOD_OUT_LOW || flags == GPIOD_OUT_HIGH) {
			raw = (flags == GPIOD_OUT_HIGH);
			/* logical value -> pad level, honouring active_low */
			port_gpio_write_raw(padcfg0, raw ^ desc->active_low);
			port_gpio_set_direction_output(padcfg0);
		}

		/*
		 * ES8336 粘合缓存：机器驱动（asoc/intel/boards/sof_es8336.c）
		 * probe 时按 "speakers-enable" 取功放 GPIO；port_asoc_stubs.c
		 * 的 force_amp_on/amp_raw 经 port_gpio_get_speaker_gpio()
		 * 复用同一个 desc（不重复持有、不重复 probe）。
		 */
		if (strcmp(con_id, "speakers-enable") == 0)
			g_port_speaker_gpio = desc;

		return desc;
	}

	return NULL;	/* optional: mapping has no such entry */
}

struct gpio_desc *port_gpio_get_speaker_gpio(void)
{
	return g_port_speaker_gpio;
}

void gpiod_lookup_stats(const struct gpio_desc *g, const char *tag)
{
	port_log("gpio: %s desc=%p padcfg0=%p raw=%#010x",
		 tag ? tag : "?", (const void *)g,
		 g ? (const void *)g->padcfg0 : NULL,
		 g ? gpiod_padcfg_raw(g) : 0xffffffff);
}

struct gpio_desc *devm_gpiod_get(struct device *dev, const char *con_id,
				 enum gpiod_flags flags)
{
	struct gpio_desc *desc = port_gpio_lookup(con_id, flags);

	/* upstream: a required GPIO failure is an ERR_PTR, never NULL */
	if (!desc)
		desc = ERR_PTR(-ENODEV);
	return desc;
}

struct gpio_desc *devm_gpiod_get_optional(struct device *dev,
					  const char *con_id,
					  enum gpiod_flags flags)
{
	return port_gpio_lookup(con_id, flags);
}

struct gpio_desc *gpiod_get_optional(struct device *dev, const char *con_id,
				     enum gpiod_flags flags)
{
	return port_gpio_lookup(con_id, flags);
}

void gpiod_set_value_cansleep(struct gpio_desc *g, int value)
{
	if (!g || !g->padcfg0)
		return;
	port_gpio_write_raw(g->padcfg0, value ^ g->active_low);
}

/* 非 cansleep 变体：本移植层 GPIO 经 pinctrl 寄存器直写，语义与 cansleep 相同 */
void gpiod_set_value(struct gpio_desc *g, int value)
{
	gpiod_set_value_cansleep(g, value);
}

/*
 * 方向设置：max98373 等驱动在 probe 时把放大器使能脚设为输出。
 * 本移植层拿到 desc 时（port_gpio_lookup）已按 acpi_gpio_mapping 完成
 * 方向/极性初始化，这里只接受输出方向并立即应用电平，不改变配置。
 */
int gpiod_direction_output(struct gpio_desc *g, int value)
{
	if (!g || !g->padcfg0)
		return -ENODEV;
	port_gpio_write_raw(g->padcfg0, value ^ g->active_low);
	return 0;
}

int gpiod_direction_input(struct gpio_desc *g)
{
	if (!g || !g->padcfg0)
		return -ENODEV;
	return 0;
}

/* 调试标签：本移植层无消费者名称存储，no-op */
void gpiod_set_consumer_name(struct gpio_desc *g, const char *name)
{
	(void)g;
	(void)name;
}

int gpiod_get_value_cansleep(const struct gpio_desc *g)
{
	if (!g || !g->padcfg0)
		return 0;
	return port_gpio_read_raw(g->padcfg0) ^ g->active_low;
}

/*
 * 诊断：读 padcfg0 原始值（bit0=TXSTATE 输出电平，bit8=TXDIS，
 * bit13:10=PMODE），供 pop-work 序列日志判读功放使能脚实际电平。
 * ⚠️ 空指针/野指针风险：g/g->padcfg0 判空后解引用。
 */
unsigned int gpiod_padcfg_raw(const struct gpio_desc *g)
{
	if (!g || !g->padcfg0)
		return 0xffffffff;	/* 无效脚位：显式标记，勿当真实电平 */
	return *(volatile uint32_t *)g->padcfg0;
}

/*
 * 诊断：按社区内 pad 序裸读 PADCFG0（不经过 gpio_desc）。
 * 用于验证 MCLK 引脚（GPP_D_19 = 全局 pin 118 → 社区 pad 51）是否被
 * BIOS 配成 native function（PMODE != 0）；PMODE=0 意味着引脚处于 GPIO
 * 模式，SSP 的 MCLK 出不到引脚，codec 无 MCLK → 配置全对但输出静音。
 * ⚠️ 空指针/野指针风险：port_gpio_padcfg0 判空后解引用。
 */
unsigned int port_gpio_dump_padcfg(unsigned int community_padno)
{
	volatile uint32_t *p = port_gpio_padcfg0(community_padno);

	if (!p)
		return 0xffffffff;
	return readl(p);
}

/*
 * PADCFG1 原始值（PADCFG0+4）：bit31=PAD_LOCKED（配置锁状态回读，除 TX）、
 * bit30=PAD_LOCKED_TX —— 与社区级 PADCFGLOCK 交叉验证锁的真实层位。
 * ⚠️ 空指针风险：port_gpio_padcfg0 判空自理。
 */
unsigned int port_gpio_dump_padcfg1(unsigned int community_padno)
{
	volatile uint32_t *p = port_gpio_padcfg0(community_padno);

	if (!p)
		return 0xffffffff;
	return readl(p + 1);
}

/*
 * 把指定社区 pad 配成 native function（PMODE=pmode），并清 TXDIS 使能输出。
 * 用于 I2S_MCLK1_OUT（GPP_D_19）：BIOS 默认 GPIO 模式（PMODE=0）导致
 * MCLK 不出引脚、codec 无时钟。设回 native function 后 SSP 的 MCLK
 * 才能到达 ES8316。
 * ⚠️ 空指针/野指针风险：port_gpio_padcfg0 判空后解引用；读写 MMIO
 * 必须在有 bar 映射后进行（probe/ucm 已完成时调用）。
 */
void port_gpio_set_native(unsigned int community_padno, unsigned int pmode)
{
	volatile uint32_t *p = port_gpio_padcfg0(community_padno);
	uint32_t v;

	if (!p)
		return;

	v = readl(p);
	v &= ~PADCFG0_PMODE_MASK;
	v |= (pmode << PADCFG0_PMODE_SHIFT) & PADCFG0_PMODE_MASK;
	v &= ~PADCFG0_GPIOTXDIS;	/* 输出使能 */
	writel(v, p);
}

/*
 * 诊断：读 PADCFGLOCK（社区偏移 0x080）确认 pad 是否被锁。
 * TGL-LP 的 GPP_D 组（community 1，reg_num=2）：
 *   lock 寄存器 = community + 0x80 + 2*8 = community + 0x90
 *   GPP_D_19 的 gpp_offset = 19 → BIT(19)
 * 若置位 = PAD_LOCKED（配置寄存器只读，写忽略）。
 */
unsigned int port_gpio_dump_lock(unsigned int community_padno)
{
	volatile uint32_t *community = port_gpio_community(0x006d0000);

	if (!community)
		return 0xffffffff;
	return readl(community + (0x80 + 2 * 8) / 4);
}

/*
 * GPP_D 组 pad 的 PADCFGOWN 原始值（host ownership）。
 * 语义来自 VoodooGPIO 源码（TGL-LP 表，与 ADL-P 布局一致）：
 *   寄存器 = community + 0x020(PADCFGOWN) + padown_num*4 + gpp*4
 *   GPP_D 是 community1 第 3 组（GPP_S=0/GPP_H=1/GPP_D=2）→ padown_num=2
 *   gpp = 组内偏移/8（PADOWN_GPP），4-bit/段，0=host 拥有，非 0=ACPI/CSME 等。
 * 若 pad 非 host 拥有，host 对 PADCFG0 的写入（PMODE/TXDIS）会被硬件忽略
 * —— MCLK pad native 写不生效的头号嫌疑（比锁更隐蔽）。
 * ⚠️ 空指针风险：community 判空；读取偏移 0x020..0x038 固定在社区窗口内。
 */
unsigned int port_gpio_dump_own(unsigned int community_padno)
{
	volatile uint32_t *community = port_gpio_community(0x006d0000);
	unsigned int gpp_offset, gpp;

	if (!community)
		return 0xffffffff;
	gpp_offset = community_padno - 32;	/* GPP_D_n */
	gpp = gpp_offset / 8;
	return readl(community + (0x020 + 2 * 4 + gpp * 4) / 4);
}

/*
 * 解锁 PADCFGLOCK 中指定 pad 的锁位（TGL-LP 的 PADCFGLOCK 为 RW，
 * 读-清-写）。GPP_D_19（I2S_MCLK1_OUT）被 BIOS 锁定后 PADCFG 只读，
 * 无法配成 native function —— 这是 MCLK 修复写没生效的原因。
 * ⚠️ 空指针/野指针风险：community 映射判空；lock 寄存器偏移按
 * pinctrl-intel.c 的 padcfglock_offset + reg_num*8 计算（GPP_D reg_num=2）。
 */
void port_gpio_unlock_pad(unsigned int gpp_offset)
{
	volatile uint32_t *community = port_gpio_community(0x006d0000);
	volatile uint32_t *lockreg;
	uint32_t v;

	if (!community)
		return;

	lockreg = community + (0x80 + 2 * 8) / 4;	/* GPP_D 组 lock 寄存器 */
	/*
	 * TGL-LP 的 PADCFGLOCK 为 W1C（write-1-to-clear）：写 1 清该位，
	 * 写 0 无影响。此前用 RW 语义（v &= ~BIT）写 0，读回锁位仍在。
	 */
	writel(BIT(gpp_offset), lockreg);
	g_last_lockreg_after_unlock = readl(lockreg);
	port_log("gpio: unlock GPP_D_%u (W1C), lockreg=0x%08x\n",
		 gpp_offset, g_last_lockreg_after_unlock);
}

void gpiod_put(struct gpio_desc *g)
{
	kfree(g);
}
