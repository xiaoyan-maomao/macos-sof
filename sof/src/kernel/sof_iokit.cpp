/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * sof_iokit.cpp - the only place that touches IOKit C++ objects on behalf of
 * the C core: physically contiguous DMA buffers, PCI config space and MSI.
 */

#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/pci/IOPCIDevice.h>

#include <sofhost/port_host.h>

/* ------------------------------------------------------------------- DMA */

int sof_dma_alloc(sof_dma_buf_t *buf, uint32_t size)
{
	IOBufferMemoryDescriptor *md;
	uint64_t paddr;
	void *vaddr;

	if (!buf || size == 0)
		return -EINVAL;

	bzero(buf, sizeof(*buf));

	/*
	 * The DSP programs the host DMA with 32 bit physical addresses, so the
	 * buffer has to be physically contiguous and below 4 GiB.
	 */
	md = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task,
			kIOMemoryPhysicallyContiguous | kIODirectionInOut,
			size, 0xffffffffULL);
	if (!md)
		return -ENOMEM;

	if (md->prepare(kIODirectionInOut) != kIOReturnSuccess) {
		md->release();
		return -ENOMEM;
	}

	paddr = md->getPhysicalAddress();
	vaddr = md->getBytesNoCopy();
	if (!paddr || !vaddr || (paddr + size - 1) > 0xffffffffULL) {
		sof_err("DMA buffer outside the 32 bit window (paddr 0x%llx)",
			(unsigned long long)paddr);
		md->complete(kIODirectionInOut);
		md->release();
		return -ENOMEM;
	}

	buf->md = md;
	buf->vaddr = vaddr;
	buf->paddr = paddr;
	buf->size = size;

	bzero(vaddr, size);
	return 0;
}

void sof_dma_free(sof_dma_buf_t *buf)
{
	IOBufferMemoryDescriptor *md;

	if (!buf || !buf->md)
		return;

	md = (IOBufferMemoryDescriptor *)buf->md;
	md->complete(kIODirectionInOut);
	md->release();
	bzero(buf, sizeof(*buf));
}

void sof_dma_sync(sof_dma_buf_t *buf, bool to_device)
{
	IOBufferMemoryDescriptor *md;

	if (!buf || !buf->md || !buf->vaddr)
		return;

	md = (IOBufferMemoryDescriptor *)buf->md;
	if (to_device)
		md->writeBytes(0, buf->vaddr, buf->size);
	else
		md->readBytes(0, buf->vaddr, buf->size);
}

/* ------------------------------------------------------- ES8336 over I2C2 */

/*
 * ES8336 挂在 I2C2（PCI 8086:51ea）上，与触控板共用同一颗 DesignWare
 * 控制器，由 VoodooI2C 独占驱动（电源管理/门控/中断/锁都在 VoodooI2C 里）。
 * 我们不碰控制器寄存器，直接通过 VoodooI2CDeviceNub 公开的平台函数接口
 * "VoodooI2CTransfer"（VoodooI2CTransferRequest）发标准 I2C 读写：
 *   - nub 自己走 command gate / workloop，与触控板访问天然串行；
 *   - 控制器被 VoodooI2C 关掉/上电/重新配置都不影响我们；
 *   - 不需要链接 VoodooI2C（callPlatformFunction 动态分发），也不需要
 *     VoodooI2C 提前加载：首次访问时从 I2C2 PCI 节点沿 IOService 平面查找
 *     nub（ESSX8336），找不到就返回 -ENODEV，下一次访问再试。
 */
#include <IOKit/IOService.h>
#include <IOKit/IORegistryEntry.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/c++/OSNumber.h>

#define ES_I2C_PCI_ID		"pci8086,51ea"
#define ES8336_ACPI_NAME	"ESSX8336"
#define ES8336_I2C_ADDR		0x10

struct es8336_ctx {
	IOService	*nub;		/* VoodooI2CDeviceNub for ESSX8336 */
	UInt16		addr;		/* 7-bit slave address from nub */
	bool		present;
	int		last_error;
	unsigned int	xfers;
	unsigned int	errors;
	char		status[96];
};

static struct es8336_ctx g_es;
static const OSSymbol *g_es_xfer_sym;

/* 与 VoodooI2CDeviceNub.hpp 的 VoodooI2CTransferRequest 二进制一致 */
struct es_i2c_xfer_req {
	const UInt8	*write_buffer;
	UInt8		*read_buffer;
	UInt16		write_length;
	UInt16		read_length;
	UInt16		address;
	UInt16		flags;
};

/*
 * OSDynamicCast(OSString/IOService) 会引用未导出的 ::metaClass 符号导致
 * kext 链接被拒（OSNumber/OSData 等已用的才可引）。这里改用运行时
 * metaCast() / isEqualTo(const OSMetaClassBase*)，都是虚函数，不产生
 * 新的链接依赖。name/IOName/compatible 可能是 OSData 或 OSString，
 * 用比较串的 isEqualTo(基类版) 两者都覆盖。
 */
static bool es_nub_is_8336(IORegistryEntry *svc)
{
	OSObject *o;
	OSNumber *num;
	static const OSString *cmp;

	if (!svc)
		return false;
	/* 只有 VoodooI2CDeviceNub 会有解码后的 i2cAddress 属性 */
	num = OSDynamicCast(OSNumber, svc->getProperty("i2cAddress"));
	if (num == nullptr)
		return false;

	if (!cmp) {
		cmp = OSString::withCString(ES8336_ACPI_NAME);
		if (!cmp)
			return false;
	}

	o = svc->getProperty("IOName");
	if (o && cmp->isEqualTo(o))
		return true;
	o = svc->getProperty("name");
	if (o && cmp->isEqualTo(o))
		return true;
	o = svc->getProperty("compatible");
	if (o && cmp->isEqualTo(o))
		return true;

	return false;
}

/* I2C2 的 PCI 设备（触控板+codec 共用控制器），此前已验证 nameMatching 可匹配 */
static IOService *es_i2c_find_pci(void)
{
	OSDictionary *matching;
	OSIterator *iter;
	IOService *svc = NULL;

	matching = IOService::nameMatching(ES_I2C_PCI_ID);
	if (!matching)
		return NULL;
	iter = IOService::getMatchingServices(matching);
	matching->release();
	if (!iter)
		return NULL;

	svc = (IOService *)iter->getNextObject();
	if (svc)
		svc->retain();
	iter->release();
	return svc;
}

/*
 * 沿 IOService 平面向下走：I2C2 IOPCIDevice -> VoodooI2CPCIController ->
 * VoodooI2CControllerNub -> VoodooI2CControllerDriver -> ESSX(nub)。
 * 不能用 nameMatching("ESSX8336")：nub 的注册名是 ACPI 短名 "ESSX"，
 * compareName 匹配不到。深度限制 6，够覆盖这条链。
 */
static IOService *es_i2c_walk_nub(IORegistryEntry *from, unsigned int depth)
{
	OSIterator *iter;
	IORegistryEntry *child;
	IOService *found = NULL;

	if (depth > 6 || !from)
		return NULL;

	iter = from->getChildIterator(gIOServicePlane);
	if (!iter)
		return NULL;

	while (!found && (child = (IORegistryEntry *)iter->getNextObject())) {
		/*
		 * IOService 平面上的注册项都是 IOService 派生对象；
		 * metaCast("IOService") 运行时校验后转 IOService*，
		 * 避免引用未导出的 IOService::metaClass 链接符号。
		 */
		if (!child->metaCast("IOService"))
			continue;
		IOService *svc = (IOService *)child;

		if (es_nub_is_8336(svc)) {
			svc->retain();
			found = svc;
			break;
		}
		found = es_i2c_walk_nub(svc, depth + 1);
	}
	iter->release();
	return found;
}

static IOService *es_i2c_find_nub(void)
{
	IOService *pci, *nub;

	pci = es_i2c_find_pci();
	if (!pci)
		return NULL;
	nub = es_i2c_walk_nub(pci, 0);
	pci->release();
	return nub;
}

static int es_i2c_ensure_nub(void)
{
	IOService *nub;
	OSNumber *num;

	if (g_es.nub)
		return 0;

	nub = es_i2c_find_nub();
	if (!nub) {
		snprintf(g_es.status, sizeof(g_es.status),
			 "VoodooI2CDeviceNub for ESSX8336 not ready");
		return -ENODEV;
	}

	g_es.addr = ES8336_I2C_ADDR;
	num = OSDynamicCast(OSNumber, nub->getProperty("i2cAddress"));
	if (num != nullptr) {
		unsigned int a = num->unsigned32BitValue();

		if (a >= 0x08 && a <= 0x77)
			g_es.addr = (UInt16)a;
	}
	g_es.nub = nub;
	sof_info("ES8336: attached to VoodooI2C nub at 0x%02x", g_es.addr);
	return 0;
}

static int es_i2c_xfer(UInt16 addr, const UInt8 *wbuf, UInt16 wlen,
		       UInt8 *rbuf, UInt16 rlen)
{
	struct es_i2c_xfer_req req;
	IOReturn ret;

	if (es_i2c_ensure_nub() < 0)
		return -ENODEV;

	if (!g_es_xfer_sym) {
		g_es_xfer_sym = OSSymbol::withCString("VoodooI2CTransfer");
		if (!g_es_xfer_sym)
			return -ENOMEM;
	}

	req.write_buffer = wbuf;
	req.read_buffer = rbuf;
	req.write_length = wlen;
	req.read_length = rlen;
	req.address = addr;
	req.flags = 0;

	g_es.xfers++;
	ret = g_es.nub->callPlatformFunction(g_es_xfer_sym, false, &req,
					     NULL, NULL, NULL);
	if (ret != kIOReturnSuccess) {
		g_es.errors++;
		g_es.last_error = -EIO;
		snprintf(g_es.status, sizeof(g_es.status),
			 "VoodooI2CTransfer failed 0x%x (w%u r%u addr 0x%02x)",
			 (unsigned int)ret, (unsigned int)wlen,
			 (unsigned int)rlen, (unsigned int)addr);
		return -EIO;
	}

	if (!g_es.present) {
		g_es.present = true;
		g_es.last_error = 0;
		snprintf(g_es.status, sizeof(g_es.status),
			 "ES8336 via VoodooI2C (addr 0x%02x)", g_es.addr);
	}
	return 0;
}

/* 寄存器/值均按大端组帧（与 regmap-i2c 一致），支持 1..2 字节宽度 */
static int es_i2c_reg_write(unsigned addr, unsigned reg_bytes,
			    unsigned val_bytes, unsigned reg, unsigned val)
{
	UInt8 buf[4];
	unsigned int i, n = 0;

	if (!addr || !reg_bytes || !val_bytes ||
	    reg_bytes > 2 || val_bytes > 2)
		return -EINVAL;

	for (i = reg_bytes; i > 0; i--)
		buf[n++] = (UInt8)((reg >> ((i - 1) * 8)) & 0xff);
	for (i = val_bytes; i > 0; i--)
		buf[n++] = (UInt8)((val >> ((i - 1) * 8)) & 0xff);

	return es_i2c_xfer((UInt16)addr, buf, (UInt16)n, NULL, 0);
}

static int es_i2c_reg_read(unsigned addr, unsigned reg_bytes,
			   unsigned val_bytes, unsigned reg, unsigned *val)
{
	UInt8 wbuf[2], rbuf[2];
	unsigned int i, acc = 0;
	int ret;

	if (!addr || !val || !reg_bytes || !val_bytes ||
	    reg_bytes > 2 || val_bytes > 2)
		return -EINVAL;

	for (i = 0; i < reg_bytes; i++)
		wbuf[i] = (UInt8)((reg >> ((reg_bytes - 1 - i) * 8)) & 0xff);

	ret = es_i2c_xfer((UInt16)addr, wbuf, (UInt16)reg_bytes,
			  rbuf, (UInt16)val_bytes);
	if (ret < 0)
		return ret;

	for (i = 0; i < val_bytes; i++)
		acc = (acc << 8) | rbuf[i];
	*val = acc;
	return 0;
}

/* 自检：通过 VoodooI2C 读一次 ES8336 ID；失败不缓存状态，下次访问重试 */
extern "C" int sof_es8336_init(void *client)
{
	unsigned int id = 0;
	int ret;

	(void)client;
	ret = es_i2c_ensure_nub();
	if (ret < 0) {
		g_es.last_error = ret;
		sof_info("ES8336: VoodooI2C nub not ready (%d), will retry lazily",
			 ret);
		return ret;
	}

	ret = es_i2c_reg_read(g_es.addr, 1, 1, 0x00, &id);
	if (ret < 0) {
		snprintf(g_es.status, sizeof(g_es.status),
			 "no ACK at 0x%02x (%d)", (unsigned int)g_es.addr, ret);
		g_es.last_error = ret;
		return ret;
	}

	g_es.present = true;
	g_es.last_error = 0;
	snprintf(g_es.status, sizeof(g_es.status),
		 "ES8336 via VoodooI2C (addr 0x%02x, id 0x%02x)",
		 (unsigned int)g_es.addr, id & 0xff);
	sof_info("%s", g_es.status);
	return 0;
}

extern "C" int port_es_codec_read(unsigned int reg, unsigned int *val)
{
	if (!val)
		return -EINVAL;
	return es_i2c_reg_read(ES8336_I2C_ADDR, 1, 1, reg, val);
}

extern "C" int port_es_codec_write(unsigned int reg, unsigned int val)
{
	return es_i2c_reg_write(ES8336_I2C_ADDR, 1, 1, reg, val);
}

extern "C" int port_i2c_reg_write(unsigned addr, unsigned reg_bytes,
				  unsigned val_bytes, unsigned reg,
				  unsigned val)
{
	return es_i2c_reg_write(addr, reg_bytes, val_bytes, reg, val);
}

extern "C" int port_i2c_reg_read(unsigned addr, unsigned reg_bytes,
				 unsigned val_bytes, unsigned reg,
				 unsigned *val)
{
	return es_i2c_reg_read(addr, reg_bytes, val_bytes, reg, val);
}

extern "C" int sof_es8336_present(void)
{
	return g_es.present ? 1 : 0;
}

extern "C" const char *sof_es8336_status(void)
{
	return g_es.status[0] ? g_es.status : "not probed";
}

/* Read back the registers that decide whether the analog playback path is
 * actually live; published in IORegistry for debugging without kernel logs. */
extern "C" void sof_es8336_dump(char *buf, size_t size)
{
	/*
	 * 全寄存器文件（0x00..0x45）：
	 *   0x02 CLKSEL（时钟源：MCLK pad vs BCLK 派生——无 MCLK 时必须看它）
	 *   0x03..0x08 ADC/DAC 分频器（hw_params 按 sysclk 计算）
	 *   0x09..0x0b 串口格式（I2S 字长/格式）
	 *   0x22/0x23/0x26/0x27 ADC 路径（采集方向）
	 *   0x2e? DAC 淡入等；0x44/0x45 复用/GPIO
	 * 每寄存器一次 VoodooI2C 读，共 ~70 次（与此前 18 次同类）。
	 */
	static uint8_t regs[0x46];
	static bool regs_init;

	if (!regs_init) {
		for (unsigned int k = 0; k < 0x46; k++)
			regs[k] = (uint8_t)k;
		regs_init = true;
	}
	size_t off = 0;
	unsigned int i;

	if (!buf || !size)
		return;

	buf[0] = 0;
	if (!g_es.present)
		return;

	for (i = 0; i < sizeof(regs) / sizeof(regs[0]); i++) {
		unsigned int v = 0xff;
		int ret = es_i2c_reg_read(g_es.addr, 1, 1, regs[i], &v);
		int n;

		n = snprintf(buf + off, size - off, "%02x:%s%02x ",
			     regs[i], ret < 0 ? "??" : "", v & 0xff);
		if (n < 0 || (size_t)n >= size - off)
			break;
		off += n;
	}
}

extern "C" void sof_es8336_free(void)
{
	if (g_es.nub) {
		g_es.nub->release();
		g_es.nub = NULL;
	}
	if (g_es_xfer_sym) {
		((OSSymbol *)g_es_xfer_sym)->release();
		g_es_xfer_sym = NULL;
	}
	g_es.addr = ES8336_I2C_ADDR;
	g_es.present = false;
	g_es.status[0] = 0;
}
