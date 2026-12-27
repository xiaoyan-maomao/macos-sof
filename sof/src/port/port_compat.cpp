/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * port_compat.cpp - implementations of the Linux kernel API shims.
 *
 * This is the only file in the port that talks to IOKit for OS services:
 * memory, locks, waiting, work items, PCI config space, BAR mapping, interrupt
 * registration, firmware hand-off and coherent DMA buffers.  The ported SOF
 * sources call the port_*() entry points through include/port/linux/*.h.
 */

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/IOFilterInterruptEventSource.h>
#include <IOKit/IOWorkLoop.h>
#include <libkern/c++/OSDictionary.h>
#include <mach/mach_time.h>
#include <stdarg.h>

extern "C" {
#include <linux/kernel.h>
#include <linux/clk-provider.h>
#include <linux/pci.h>
#include <linux/firmware.h>
#include <linux/interrupt.h>
#include <sound/memalloc.h>
}

extern "C" irqreturn_t hda_dsp_ipc_pump(int irq, void *context);

/* the ported headers map these onto port_* helpers; keep the ObjC names here */
#undef complete
#undef kfree
#undef kmalloc
#undef kzalloc

extern "C" {
#include <linux/port_fw.h>
extern const uint8_t sof_tplg_es8336[];
extern const uint32_t sof_tplg_es8336_size;
}

/* last DMA allocation failure, exported to IORegistry for early-boot diagnosis */
unsigned long port_dma_fail_size;
unsigned long port_dma_fail_code;

/* the IOPCIDevice of the device currently being probed */
static IOPCIDevice *g_pci;
static IOWorkLoop *g_wl;
static OSObject *g_irq_owner;
static IOFilterInterruptEventSource *g_existing_irq;
static IOFilterInterruptEventSource *g_irq;
static irq_handler_t g_irq_filter;
static irqreturn_t (*g_irq_thread)(int, void *);
static void *g_irq_devid;

/* flight recorder: last SOF messages, published to IORegistry on probe failure */
/*
 * 启动日志完整保留：此前 512 行环形会被固件加载/拓扑/绑定阶段的数百条
 * 日志冲掉 probe 早期记录（gpio/ucm/SBRG/quirk 等），导致早期 failed 无从
 * 取证。扩到 4096 行（约 640KB 内核内存），启动全程日志可完整回溯。
 */
#define PORT_LOG_KEEP	4096
#define PORT_LOG_LINE	160
static char g_log_lines[PORT_LOG_KEEP][PORT_LOG_LINE];
static unsigned int g_log_pos;

/* interrupt dispatch counters, published to IORegistry on probe failure */
static unsigned long g_irq_filter_hits;
static unsigned long g_irq_thread_hits;

extern "C" void port_set_pci(void *pci, void *wl, void *owner, void *irq)
{
	g_pci = (IOPCIDevice *)pci;
	g_wl = (IOWorkLoop *)wl;
	g_irq_owner = (OSObject *)owner;
	g_existing_irq = (IOFilterInterruptEventSource *)irq;
}

/* 取回驱动对象（I2C2 的 open() 需要它作为 client） */
extern "C" void *port_get_owner(void)
{
	return g_irq_owner;
}

/* ------------------------------------------------------------------ log */

extern "C" int scnprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, size, fmt, ap);
	va_end(ap);
	return n;
}

/*
 * Clang lowers zero-fill/bzero to the Darwin userspace entry point __bzero,
 * which the kernel does not export.  Provide it locally so the kext resolves.
 *
 * It must NOT be written as memset(): clang rewrites a zeroing memset back
 * into a call to __bzero, turning this into an infinite self-jump.  The
 * volatile store loop forces real code.
 */
extern "C" __attribute__((optnone)) void __bzero(void *ptr, size_t len)
{
	volatile unsigned char *p = (volatile unsigned char *)ptr;

	while (len--)
		*p++ = 0;
}

/*
 * 上游 %pV（struct va_format，snd_soc_ret/dev_err_probe 等）在 xnu 的
 * vsnprintf 里不存在：会被按 %p 消费一个参数并把后续参数全部错位。
 * 这里把格式串按 "%pV" 分段：普通段交给 vsnprintf（va_list 会被
 * vsnprintf 原地推进，可分段连续消费），%pV 段解引用 va_format 用
 * 内层 fmt/va 递归格式化。
 *
 * ⚠️ 空指针/野指针风险：vaf/vaf->va 为 NULL 时不解引用，按字面跳过。
 */
struct port_va_format {
	const char *fmt;
	va_list *va;
};

static void port_log_v(char *buf, size_t size, const char *fmt, va_list ap)
{
	size_t off = 0;
	const char *p = fmt;

	if (!size)
		return;
	buf[0] = '\0';

	while (*p && off + 1 < size) {
		const char *v = strstr(p, "%pV");

		if (!v) {
			vsnprintf(buf + off, size - off, p, ap);
			return;
		}

		if (v > p) {
			char seg[192];
			size_t seglen = (size_t)(v - p);

			if (seglen >= sizeof(seg))
				seglen = sizeof(seg) - 1;
			memcpy(seg, p, seglen);
			seg[seglen] = '\0';
			{
				int n = vsnprintf(buf + off, size - off, seg,
						  ap);

				if (n > 0)
					off += (size_t)n < size - off - 1 ?
					       (size_t)n : size - off - 1;
			}
		}

		{
			port_va_format *vaf = va_arg(ap, port_va_format *);

			if (vaf && vaf->fmt && vaf->va) {
				int n = vsnprintf(buf + off, size - off,
						  vaf->fmt, *vaf->va);

				if (n > 0)
					off += (size_t)n < size - off - 1 ?
					       (size_t)n : size - off - 1;
			}
		}

		p = v + 3;
	}
}

extern "C" void port_log(const char *fmt, ...)
{
	char buf[256];
	va_list ap;

	va_start(ap, fmt);
	port_log_v(buf, sizeof(buf), fmt, ap);
	va_end(ap);

	/* 上游很多 dev_xxx 的格式串带换行；压平后 IORegistry 一行一条 */
	{
		char *p = buf;

		while (*p) {
			if (*p == '\n' || *p == '\r' || *p == '\t')
				*p = ' ';
			p++;
		}
	}

	IOLog("SOF: %s\n", buf);

	{
		/* 环形日志加相对毫秒前缀：IORegistry 的 SOF-LogN 按属性名
		 * 排序，时序全乱——有 [ms] 前缀才能重建 boot 时间线。
		 * t0 取第一条日志时刻；IOLog 保持无前缀（系统日志自带时间）。 */
		static unsigned long t0;
		unsigned long now = port_jiffies();
		char tsbuf[PORT_LOG_LINE];
		unsigned int slot = g_log_pos % PORT_LOG_KEEP;

		if (!t0)
			t0 = now ? now : 1;
		snprintf(tsbuf, sizeof(tsbuf), "[%7lu.%03lu] %s",
			 (unsigned long)((now - t0) / 1000UL),
			 (unsigned long)((now - t0) % 1000UL), buf);
		strlcpy(g_log_lines[slot], tsbuf, PORT_LOG_LINE);
		g_log_pos++;
	}
}

extern "C" const char *port_log_history(void)
{
	static char hist[PORT_LOG_KEEP * (PORT_LOG_LINE + 4)];
	unsigned int start = g_log_pos > PORT_LOG_KEEP ? g_log_pos - PORT_LOG_KEEP : 0;
	size_t off = 0;
	unsigned int i;

	hist[0] = 0;
	for (i = start; i < g_log_pos; i++) {
		unsigned int slot = i % PORT_LOG_KEEP;
		int n = snprintf(hist + off, sizeof(hist) - off, "%s | ",
				 g_log_lines[slot]);

		if (n < 0 || (size_t)n >= sizeof(hist) - off)
			break;
		off += n;
	}
	/* drop the trailing separator */
	if (off >= 3)
		hist[off - 3] = 0;
	return hist;
}

/* idx 0 is the most recent line; short per-entry properties survive the
 * truncation that long IORegistry strings suffer when they are copied out */
extern "C" const char *port_log_entry(unsigned int idx)
{
	unsigned int n = g_log_pos < PORT_LOG_KEEP ? g_log_pos : PORT_LOG_KEEP;

	if (idx >= n)
		return "";

	return g_log_lines[(g_log_pos - 1 - idx) % PORT_LOG_KEEP];
}

/* ----------------------------------------------------------- allocation */

/*
 * Every allocation carries its size so that kfree() can hand IOFree() the
 * exact byte count - IOFree() panics on a zero size, and the kernel API has
 * no sizeless free.
 */
struct port_alloc_hdr {
	size_t size;
};

extern "C" void *port_kmalloc(size_t size, gfp_t flags)
{
	struct port_alloc_hdr *h;

	(void)flags;
	if (!size)
		return NULL;
	h = (struct port_alloc_hdr *)IOMalloc(size + sizeof(*h));
	if (!h) {
		port_log("kmalloc: failed, size %lu", (unsigned long)size);
		return NULL;
	}
	h->size = size;
	return (void *)(h + 1);
}

extern "C" void *port_kzalloc(size_t size, gfp_t flags)
{
	void *p = port_kmalloc(size, flags);

	if (p)
		bzero(p, size);
	return p;
}

extern "C" void *port_kcalloc(size_t n, size_t size, gfp_t flags)
{
	/* keep the allocation header so port_kfree()/vfree() stay valid */
	return port_kzalloc(n * size, flags);
}

extern "C" size_t port_ksize(const void *ptr)
{
	const struct port_alloc_hdr *h;

	if (!ptr)
		return 0;
	h = (const struct port_alloc_hdr *)ptr - 1;
	return h->size;
}

extern "C" void port_kfree(const void *ptr)
{
	struct port_alloc_hdr *h;

	if (!ptr)
		return;
	h = (struct port_alloc_hdr *)ptr - 1;
	IOFree(h, h->size + sizeof(*h));
}

extern "C" void *port_vzalloc(size_t size) { return port_kzalloc(size, 0); }
extern "C" void port_vfree(const void *addr) { port_kfree(addr); }

extern "C" void *port_kmemdup(const void *src, size_t len, gfp_t flags)
{
	void *p = port_kmalloc(len, flags);

	if (p && src)
		memcpy(p, src, len);
	return p;
}

extern "C" char *port_kstrdup(const char *s, gfp_t flags)
{
	size_t len;

	if (!s)
		return NULL;
	len = strlen(s) + 1;
	return (char *)port_kmemdup(s, len, flags);
}

extern "C" char *port_kasprintf(gfp_t flags, const char *fmt, ...)
{
	char buf[256];
	va_list ap;

	(void)flags;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	return port_kstrdup(buf, 0);
}

/* devm is not tracked: the driver object lives for the lifetime of the kext */
extern "C" void *port_devm_kzalloc(void *dev, size_t size, gfp_t flags)
{
	void *p;

	(void)dev;
	p = port_kzalloc(size, flags);
	if (!p) {
		port_dma_fail_code = 5;
		port_log("diag: devm_kzalloc FAIL size=%lu", (unsigned long)size);
	}
	return p;
}

extern "C" void *port_devm_kcalloc(void *dev, size_t n, size_t size, gfp_t flags)
{
	(void)dev;
	return port_kcalloc(n, size, flags);
}

/* ----------------------------------------------------------------- time */

extern "C" unsigned long port_jiffies(void)
{
	return (unsigned long)(mach_absolute_time() / 1000000ULL);
}

/* ----------------------------------------------------------- completion */

extern "C" void port_init_completion(struct completion *c)
{
	if (!c)
		return;
	/*
	 * The completion is polled (see port_wait_for_completion_timeout), so
	 * no lock is needed.  Allocating one here leaked an IOLock on every
	 * init_completion() in the ported probe/remove paths.
	 */
	c->lock = NULL;
	c->done = 0;
}

extern "C" void port_reinit_completion(struct completion *c)
{
	if (c)
		c->done = 0;
}

extern "C" void port_complete(struct completion *c)
{
	if (c)
		c->done = 1;
}

extern "C" unsigned long port_wait_for_completion_timeout(struct completion *c, unsigned long timeout)
{
	unsigned long waited = 0;

	if (!c)
		return 0;

	while (!c->done) {
		if (timeout && waited >= timeout)
			return 0;
		port_wait_poll();
		IOSleep(1);
		waited++;
	}
	c->done = 0;
	return 1;
}

/* ---------------------------------------------------------------- work */

/*
 * 延迟 work 队列：Linux 的 schedule_work()/queue_work() 是异步的，在中断或
 * 持锁上下文里也不能同步执行 work 的回调。此前 delay_ms==0 时直接
 * work->func(work) 同步执行，导致：
 *   hda_dsp_stream_threaded_handler（持 bus->reg_lock 自旋锁）
 *   → hda_dsp_stream_check → snd_sof_pcm_period_elapsed
 *   → schedule_work(period_elapsed_work) 同步执行
 *   → snd_pcm_period_elapsed → xrun stop trigger
 *   → hda_dsp_stream_hw_free → spin_lock(&bus->reg_lock) 递归再加锁
 *   → macOS hwlock 递归锁 panic（2026-12-20 09:07）。
 * 现统一入队，由 workloop 上的 10ms/250ms 定时器（port_delayed_work_tick）
 * 在安全的线程上下文里到期执行；所有 works 都按 delay 排期。
 */
struct delayed_work_entry {
	struct work_struct *work;
	uint64_t deadline_ms;	/* port_jiffies() 时刻 */
};
#define PORT_MAX_DELAYED_WORK 32
static struct delayed_work_entry g_delayed_work[PORT_MAX_DELAYED_WORK];
static unsigned int g_delayed_work_count;

extern "C" int port_schedule_work(struct work_struct *work, unsigned long delay_ms)
{
	unsigned int i;

	if (!work || !work->func)
		return 0;

	/* 已有同一 work 的登记则更新到期时刻，不重复入队 */
	for (i = 0; i < g_delayed_work_count; i++) {
		if (g_delayed_work[i].work == work) {
			g_delayed_work[i].deadline_ms =
				port_jiffies() + (uint64_t)delay_ms;
			return 1;
		}
	}
	if (g_delayed_work_count >= PORT_MAX_DELAYED_WORK)
		return 0;
	g_delayed_work[g_delayed_work_count].work = work;
	g_delayed_work[g_delayed_work_count].deadline_ms =
		port_jiffies() + (uint64_t)delay_ms;
	g_delayed_work_count++;
	return 1;
}

extern "C" void port_delayed_work_tick(void)
{
	unsigned long now = port_jiffies();
	unsigned int budget = g_delayed_work_count;

	/* budget 限制本轮最多执行入队时已有的 work 数，避免 work 自我重排
	 * 时在同一个 tick 里无限执行 */
	while (budget-- > 0 && g_delayed_work_count > 0) {
		unsigned int i, idx = PORT_MAX_DELAYED_WORK;
		struct work_struct *w;

		for (i = 0; i < g_delayed_work_count; i++) {
			if (now >= g_delayed_work[i].deadline_ms) {
				idx = i;
				break;
			}
		}
		if (idx == PORT_MAX_DELAYED_WORK)
			break;

		w = g_delayed_work[idx].work;
		/* 先出队再执行，避免 work 内重新登记时被覆盖 */
		g_delayed_work[idx] =
			g_delayed_work[g_delayed_work_count - 1];
		g_delayed_work_count--;
		if (w && w->func)
			w->func(w);
	}
}

extern "C" bool port_cancel_work_sync(struct work_struct *work)
{
	unsigned int i;

	if (!work)
		return false;
	for (i = 0; i < g_delayed_work_count; i++) {
		if (g_delayed_work[i].work == work) {
			g_delayed_work[i] =
				g_delayed_work[g_delayed_work_count - 1];
			g_delayed_work_count--;
			return true;
		}
	}
	return false;
}

/* ------------------------------------------------------------ PCI access */

extern "C" int port_pci_read_config_byte(struct pci_dev *pci, int where, u8 *val)
{
	IOPCIDevice *d = pci ? (IOPCIDevice *)pci->iodevice : NULL;

	if (!d || !val)
		return -EINVAL;
	*val = d->configRead8((UInt8)where);
	return 0;
}

extern "C" int port_pci_read_config_word(struct pci_dev *pci, int where, u16 *val)
{
	IOPCIDevice *d = pci ? (IOPCIDevice *)pci->iodevice : NULL;

	if (!d || !val)
		return -EINVAL;
	*val = d->configRead16((UInt8)where);
	return 0;
}

extern "C" int port_pci_read_config_dword(struct pci_dev *pci, int where, u32 *val)
{
	IOPCIDevice *d = pci ? (IOPCIDevice *)pci->iodevice : NULL;

	if (!d || !val)
		return -EINVAL;
	*val = d->configRead32((UInt8)where);
	return 0;
}

extern "C" int port_pci_write_config_byte(struct pci_dev *pci, int where, u8 val)
{
	IOPCIDevice *d = pci ? (IOPCIDevice *)pci->iodevice : NULL;

	if (!d)
		return -EINVAL;
	d->configWrite8((UInt8)where, val);
	return 0;
}

extern "C" int port_pci_write_config_word(struct pci_dev *pci, int where, u16 val)
{
	IOPCIDevice *d = pci ? (IOPCIDevice *)pci->iodevice : NULL;

	if (!d)
		return -EINVAL;
	d->configWrite16((UInt8)where, val);
	return 0;
}

extern "C" int port_pci_write_config_dword(struct pci_dev *pci, int where, u32 val)
{
	IOPCIDevice *d = pci ? (IOPCIDevice *)pci->iodevice : NULL;

	if (!d)
		return -EINVAL;
	d->configWrite32((UInt8)where, val);
	return 0;
}



/* -------------------------------------------------------- BAR mapping */

extern "C" u64 port_pci_resource_start(struct pci_dev *pci, int bar)
{
	IOPCIDevice *d = pci ? (IOPCIDevice *)pci->iodevice : NULL;
	IODeviceMemory *mem;

	if (!d)
		return 0;
	mem = d->getDeviceMemoryWithRegister(kIOPCIConfigBaseAddress0 + 4 * bar);
	return mem ? mem->getPhysicalAddress() : 0;
}

extern "C" u64 port_pci_resource_len(struct pci_dev *pci, int bar)
{
	IOPCIDevice *d = pci ? (IOPCIDevice *)pci->iodevice : NULL;
	IODeviceMemory *mem;

	if (!d)
		return 0;
	mem = d->getDeviceMemoryWithRegister(kIOPCIConfigBaseAddress0 + 4 * bar);
	return mem ? mem->getLength() : 0;
}

/*
 * Session-scoped BAR mappings.  hda_dsp_probe() maps BAR0 and BAR4 and
 * hda_dsp_remove()/remove_late() call iounmap() on both.  Keeping the
 * IOMemoryMap around lets iounmap() actually release it instead of leaking a
 * mapping (and its IODeviceMemory reference) on every load.
 */
struct port_bar_map {
	void		*addr;
	IOMemoryMap	*map;
};

static struct port_bar_map g_bar_maps[8];

/* true=已登记；false=表满（调用方必须放弃该 map，返回 NULL 给上层） */
static bool port_pci_add_bar_map(void *addr, IOMemoryMap *map)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(g_bar_maps); i++) {
		if (!g_bar_maps[i].addr) {
			g_bar_maps[i].addr = addr;
			g_bar_maps[i].map = map;
			return true;
		}
	}
	return false;	/* 不释放：由调用方决定回滚方式，防止把仍在使用的地址悬空 */
}

extern "C" void *port_pci_ioremap_bar(struct pci_dev *pci, int bar)
{
	IOPCIDevice *d = pci ? (IOPCIDevice *)pci->iodevice : NULL;
	IODeviceMemory *mem;
	IOMemoryMap *map;
	unsigned long long phys;
	IOByteCount want;

	if (!d)
		return NULL;

	mem = d->getDeviceMemoryWithRegister(kIOPCIConfigBaseAddress0 + 4 * bar);
	if (!mem)
		return NULL;
	map = mem->map();
	if (!map)
		return NULL;

	/*
	 * Intel HDA controller BAR0 按 spec 解码 0x4000（vendor 区
	 * 0x1000-0x2000：EM2/L1SEN、LTRP 等都在里面）。实测 IOKit 给出的
	 * IODeviceMemory 只有 0x1000——L1SEN 关不掉，PCIe L1 门控随后把
	 * DSP 挂起（core 掉 CRST、doorbell 失效，见 pump: 采样 EM2=ffffffff）。
	 * BAR 的物理基址不会变：长度不足 0x4000 时按物理地址重映射补齐。
	 * 只读/写 0x4000 内的寄存器区，不会越界到别的设备（BAR 按 4K 对齐）。
	 */
	phys = map->getPhysicalAddress();
	if (bar == 0 && map->getLength() < 0x4000) {
		IOMemoryMap *big;

		port_log("pci: BAR0 map len=%llu < 0x4000, remap by phys %llx",
			 (unsigned long long)map->getLength(), phys);
		IOMemoryDescriptor *bigDesc =
			IOMemoryDescriptor::withPhysicalAddress(
				(IOPhysicalAddress)phys, 0x4000,
				kIODirectionIn | kIODirectionOut);

		/* map() 后 map 持有 descriptor 引用，先放掉临时引用（同 739 模式） */
		big = bigDesc ? bigDesc->map() : NULL;
		if (bigDesc)
			bigDesc->release();
		if (big) {
			map->release();
			map = big;
		} else {
			port_log("pci: BAR0 remap 0x4000 FAILED, stay %llu",
				 (unsigned long long)map->getLength());
		}
	}
	port_log("pci: BAR%d mapped len=%llu phys=%llx", bar,
		 (unsigned long long)map->getLength(), phys);

	if (!port_pci_add_bar_map((void *)map->getVirtualAddress(), map)) {
		/* 登记表满：整块回滚，绝不把已释放映射的地址交给调用方 */
		map->release();
		return NULL;
	}
	return (void *)map->getVirtualAddress();
}

extern "C" void port_pci_iounmap(struct pci_dev *pci, void *addr)
{
	unsigned int i;

	(void)pci;

	for (i = 0; i < ARRAY_SIZE(g_bar_maps); i++) {
		if (g_bar_maps[i].addr == addr) {
			g_bar_maps[i].map->release();
			g_bar_maps[i].addr = NULL;
			g_bar_maps[i].map = NULL;
			return;
		}
	}
}

/* release anything the ported driver did not iounmap(), e.g. after a boot
 * that failed half-way through hda_dsp_probe() */
extern "C" void port_pci_iounmap_all(void)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(g_bar_maps); i++) {
		if (g_bar_maps[i].addr) {
			g_bar_maps[i].map->release();
			g_bar_maps[i].addr = NULL;
			g_bar_maps[i].map = NULL;
		}
	}
}

/*
 * Physical-address ioremap.  The GPIO controller (GPI0 / INTC1055) is not a
 * PCI device: its communities live at SBRG + offset inside the PCH private
 * register space, so port_gpiolib.c maps them by physical address, the same
 * way Linux devm_platform_ioremap_resource() maps what ACPI put in _CRS.
 */
extern "C" void *port_phys_ioremap(uint64_t phys, size_t len)
{
	IOMemoryDescriptor *md;
	IOMemoryMap *map;

	md = IOMemoryDescriptor::withPhysicalAddress(
		(IOPhysicalAddress)phys, (IOByteCount)len,
		kIODirectionIn | kIODirectionOut);
	if (!md)
		return NULL;

	map = md->map();
	/* the map holds its own reference to the descriptor */
	md->release();
	if (!map)
		return NULL;

	/* 登记失败 = 无人持有 → 必须就地释放，否则永久泄漏 */
	if (!port_pci_add_bar_map((void *)map->getVirtualAddress(), map)) {
		map->release();
		return NULL;
	}
	return (void *)map->getVirtualAddress();
}

extern "C" void port_phys_unmap(void *addr)
{
	port_pci_iounmap(NULL, addr);
}

/* ------------------------------------------------------------ IRQ setup */

static bool port_irq_filter(OSObject *owner, IOFilterInterruptEventSource *src)
{
	(void)owner;
	(void)src;
	if (!g_irq_filter)
		return false;
	return g_irq_filter(0, g_irq_devid) != IRQ_NONE;
}

static void port_irq_action(OSObject *owner, IOInterruptEventSource *src, int count)
{
	(void)owner;
	(void)src;
	(void)count;
	if (g_irq_thread)
		g_irq_thread(0, g_irq_devid);
}

/*
 * The IOAudio layer owns the interrupt event source and its callbacks were
 * created before the ported SOF driver called request_threaded_irq().  These
 * helpers let those callbacks hand the interrupt over to the ported handlers
 * once they are registered, instead of running the legacy IPC handler.
 */
extern "C" int port_irq_port_owned(void)
{
	return g_irq_filter != NULL && g_irq_thread != NULL;
}

extern "C" int port_irq_filter_dispatch(void)
{
	int hit;

	if (!g_irq_filter)
		return 0;
	hit = g_irq_filter(0, g_irq_devid) != IRQ_NONE;
	if (hit)
		g_irq_filter_hits++;
	return hit;
}

extern "C" void port_irq_thread_dispatch(void)
{
	if (g_irq_thread) {
		g_irq_thread_hits++;
		g_irq_thread(0, g_irq_devid);
	}
}

/*
 * IOAudio 的 performAudioEngineStart/Stop 与线程化中断共用同一个 workloop。
 * 数据面走 Linux ASoC 后会在这里同步等待 IPC 回复，因此等待循环必须自己
 * 调用一次线程中断处理函数，否则回复永远没人取。
 */
static int g_irq_pump_depth;

extern "C" void port_wait_pump_enter(void)
{
	g_irq_pump_depth++;
}

extern "C" void port_wait_pump_leave(void)
{
	if (g_irq_pump_depth > 0)
		g_irq_pump_depth--;
}

/*
 * 等待循环的 IPC 泵。必须无条件调用线程 handler：
 * - IOAudio 数据面（pump 包裹）：同步等待 IPC 回复，workloop 忙时中断
 *   action 不一定被调度，不泵回复永远没人取；
 * - boot 等待（snd_sof_run_firmware 的 wait_event_timeout）：probe 线程
 *   上下文，此时同样只能靠泵驱动 IPC——实测 boot 期间 HIPCIE DONE 闪过
 *   一次而 FW_READY 的 HIPCT BUSY 从未被处理（SOF-Irq seen=7/hit=7/
 *   thread=7 但 fw_state 停在 IN_PROGRESS），只盯内存 cond 会 2s 超时。
 * 线程 handler 自带 spin_lock(ipc_lock)，与 workloop 上的 action 并发安全；
 * wait_event 宏本身含 IOSleep，不可能在 spinlock 持有下调用。
 */
extern "C" int port_sof_fw_state(void);
extern "C" unsigned int port_ipc_hipct_peek(void);
extern "C" void port_boot_status_peek(uint32_t out[3]);
extern "C" unsigned int port_ipc_probe_send(void);
extern "C" int port_ipc_forge_ready(void);

/* 差量诊断：泵驱动 IPC 的证据 + doorbell 到达时刻 */
static int g_pump_last_fw_state = -1;
static unsigned int g_pump_polls;
static int g_pump_hipct_logged;
static int g_pump_probe_done;
static unsigned long g_pump_probe_start;
static uint32_t g_pump_last_status[3];
static int g_pump_forge_count;

/* 每轮 boot（port_sof_boot 开头）调用：清泵的差量状态，新一轮探测从零开始 */
extern "C" void port_pump_reset(void)
{
	g_pump_last_fw_state = -1;
	g_pump_polls = 0;
	g_pump_hipct_logged = 0;
	g_pump_probe_done = 0;
	g_pump_probe_start = 0;
	g_pump_forge_count = 0;
	g_pump_last_status[0] = g_pump_last_status[1] = g_pump_last_status[2] = 0;
}

extern "C" void port_wait_poll(void)
{
	int st;
	unsigned int hipct;

	if (!g_irq_thread)
		return;
	g_irq_thread_hits++;
	/*
	 * 只泵 IPC 中断，不能直接调完整线程 handler：等待可能发生在
	 * sof_ipc3_tx_msg 持 ipc mutex、或 ALSA stream 锁内的上下文中，
	 * 完整 handler 的 stream 分支会 period_elapsed → xrun stop →
	 * trigger → IPC 重入加锁 → panic（2026-12-20 02:04 实测）。
	 */
	hda_dsp_ipc_pump(0, g_irq_devid);

	st = port_sof_fw_state();
	if (st != g_pump_last_fw_state) {
		port_log("pump: IPC drove fw_state %d -> %d (poll #%lu)",
			 g_pump_last_fw_state, st, g_irq_thread_hits);
		if (st == 3 && g_pump_probe_start == 0)
			g_pump_probe_start = g_irq_thread_hits;
		g_pump_last_fw_state = st;
	}

	/* 每 128 次泵窥一次 HIPCT：doorbell 置位与否直接决定"固件没发"
	 * 还是"发了但晚于等待窗口"。命中即打（每轮 boot 至多几条）。 */
	if (++g_pump_polls % 128 == 0) {
		hipct = port_ipc_hipct_peek();
		if (hipct && !g_pump_hipct_logged) {
			port_log("pump: HIPCT=%08x seen at poll #%lu",
				 hipct, g_irq_thread_hits);
			g_pump_hipct_logged = 1;
		}
	}

	/* IPC 双向探测（boot 等待 3s 仍无 FW_READY 时，一次）：host 主动
	 * 写 HIPCI（BUSY|cmd=FW_READY）给 DSP——固件侧 IPC server 若活着
	 * 会清 BUSY 并回 reply（HIPCIE DONE 位）。据此判定 host->DSP /
	 * DSP->host 两个方向各自通不通。已用 boot_status 采样确认 CRST0=0
	 * 是正常运行态（CRST=1 才是在 reset），此前的 watchdog 写 CRST=1
	 * 是误杀 core 的操作，已撤除。 */
	if (g_pump_polls % 128 == 64 && !g_pump_probe_done &&
	    (g_irq_thread_hits - g_pump_probe_start) > 3000 &&
	    port_sof_fw_state() == 3) {
		unsigned int r = port_ipc_probe_send();

		g_pump_probe_done = 1;
		port_log("pump: IPC probe sent, result=%#x (poll #%lu)",
			 r, g_irq_thread_hits);
	}

	/* 每 512 次泵采一次 ADSPCS/FW_TRACEP/FW_STATUS 三件套：boot 后主
	 * 固件卡在哪一步由 tracep 差量直接给出（IPC server 已证活着但
	 * FW_READY 没发——看 tracep 停在哪个点）。首采登记基线，之后只在
	 * 变化时打。 */
	if (g_pump_polls % 512 == 0) {
		uint32_t st3[3];

		port_boot_status_peek(st3);
		if (st3[0] != g_pump_last_status[0] ||
		    st3[1] != g_pump_last_status[1] ||
		    st3[2] != g_pump_last_status[2]) {
			port_log("pump: ADSPCS=%08x TRACEP=%08x FWSTATUS=%08x "
				 "(poll #%lu)",
				 st3[0], st3[1], st3[2], g_irq_thread_hits);
			g_pump_last_status[0] = st3[0];
			g_pump_last_status[1] = st3[1];
			g_pump_last_status[2] = st3[2];
		}
	}

	/* 工程解锁（第二版）：probe 确认双向通之后，若 mailbox 里已有
	 * FW_READY 签名而门铃不响，host 直调 pristine 的 rx 处理链
	 * （rx_msg：读 mailbox -> do_rx_work -> FW_READY -> READY_OK）。
	 * 返回值是调用后的 fw_state，=6 表示解锁成功。限频 256ms、至多
	 * 20 次/轮；成功（state 离开 3）后条件自然停。 */
	if (g_pump_probe_done && g_pump_forge_count < 20 &&
	    g_pump_polls % 256 == 0 && port_sof_fw_state() == 3) {
		int st_after = port_ipc_forge_ready();

		if (st_after > 0) {
			g_pump_forge_count++;
			port_log("pump: rx_msg invoked directly, "
				 "fw_state now %d (attempt %d, poll #%lu)",
				 st_after, g_pump_forge_count,
				 g_irq_thread_hits);
		}
	}
}

/*
 * Drop the interrupt routing when the driver is torn down: the callbacks would
 * otherwise keep dispatching into freed state, and a reloaded instance would
 * inherit a stale owner.
 */
extern "C" void port_irq_unbind(void)
{
	g_irq_filter = NULL;
	g_irq_thread = NULL;
	g_irq_devid = NULL;
	g_irq = NULL;
	g_pci = NULL;
	g_wl = NULL;
	g_existing_irq = NULL;
	g_irq_owner = NULL;
}

extern "C" void port_irq_stats(unsigned long *filters, unsigned long *threads)
{
	if (filters)
		*filters = g_irq_filter_hits;
	if (threads)
		*threads = g_irq_thread_hits;
}

extern "C" int port_pci_alloc_irq_vectors(struct pci_dev *pci, unsigned int min,
					  unsigned int max, int msi)
{
	(void)pci;
	(void)min;
	(void)max;
	(void)msi;
	return 1;
}

extern "C" void port_pci_free_irq_vectors(struct pci_dev *pci)
{
	(void)pci;
}

extern "C" unsigned int port_pci_irq_vector(struct pci_dev *pci, unsigned int nr)
{
	(void)nr;
	return pci ? pci->irq : 0;
}

extern "C" int port_request_threaded_irq(unsigned int irq,
					 irq_handler_t handler,
					 irqreturn_t (*thread_fn)(int, void *),
					 unsigned long flags, const char *name,
					 void *dev_id)
{
	IOService *provider;
	int index;

	(void)irq;
	(void)flags;

	if (!handler)
		return -EINVAL;

	provider = (IOService *)g_pci;
	if (!provider)
		return -ENODEV;

	g_irq_filter = handler;
	g_irq_thread = thread_fn;
	g_irq_devid = dev_id;

	/* pick the PCI interrupt source the provider exposes */
	index = 0;
	{
		int type = 0;

		while (provider->getInterruptType(index, &type) == kIOReturnSuccess) {
			if (type & kIOInterruptTypePCIMessaged)
				break;
			index++;
		}
	}

	{
		int type = 0;

		if (provider->getInterruptType(index, &type) != kIOReturnSuccess)
			index = 0;
	}

	/*
	 * initHardware already registered mInterrupt on this PCI interrupt via
	 * setupInterrupt().  A second event source on the same interrupt fails,
	 * so reuse the existing one: route its callbacks into the ported SOF
	 * driver instead of creating a duplicate.
	 */
	if (g_existing_irq) {
		g_irq = g_existing_irq;
		return 0;	/* callbacks already installed by SOFAudioDevice */
	}

	/*
	 * owner must be the driver object that owns the callbacks (the legacy
	 * driver passes `this`), not the PCI provider.
	 */
	g_irq = IOFilterInterruptEventSource::filterInterruptEventSource(
			g_irq_owner ? g_irq_owner : provider,
			(IOInterruptEventAction)&port_irq_action,
			(IOFilterInterruptEventSource::Filter)&port_irq_filter,
			provider, index);
	if (!g_irq) {
		port_dma_fail_code = 2;
		return -ENOMEM;
	}

	if (!g_wl || g_wl->addEventSource(g_irq) != kIOReturnSuccess) {
		port_dma_fail_code = 4;
		port_log("irq: addEventSource failed on workloop %p", g_wl);
		g_irq->release();
		g_irq = NULL;
		return -EIO;
	}

	g_irq->enable();
	return 0;
}

extern "C" void port_free_irq(unsigned int irq, void *dev_id)
{
	(void)irq;
	(void)irq;
	(void)dev_id;

	/* a reused interrupt belongs to SOFAudioDevice - never release it here */
	if (g_irq && g_irq != g_existing_irq) {
		g_irq->disable();
		if (g_wl)
			g_wl->removeEventSource(g_irq);
		g_irq->release();
	}
	g_irq = NULL;
	g_irq_filter = NULL;
	g_irq_thread = NULL;
}

/* ----------------------------------------------------------- firmware */

extern "C" int port_request_firmware(const struct firmware **fw, const char *name,
				     struct device *dev)
{
	struct firmware *f;

	(void)dev;

	if (!fw || !name)
		return -EINVAL;
	*fw = NULL;

	f = (struct firmware *)port_kzalloc(sizeof(*f), 0);
	if (!f)
		return -ENOMEM;

	/*
	 * firmware and topology are linked into the kext and resolved against
	 * the embedded registry (src/fw/sof_fw_registry.c); the request name
	 * must match exactly what the ported driver produces (hda_machine_select
	 * derives the topology name from NHLT, e.g.
	 * "intel/sof-tplg/sof-adl-es8336-dmic4ch-ssp0.tplg"), so an unknown
	 * name is an explicit failure instead of silently handing out the
	 * wrong payload.
	 */
	if (strstr(name, ".tplg")) {
		if (!strstr(name, "sof-adl-es8336")) {
			port_log("fw: unknown topology request '%s'", name);
			port_kfree(f);
			return -ENOENT;
		}
		f->data = (const u8 *)sof_tplg_es8336;
		f->size = sof_tplg_es8336_size;
	} else if (strstr(name, ".ri")) {
		/*
		 * firmware image: strip the directory prefix
		 * ("intel/sof/sof-adl.ri" -> "sof-adl.ri") and resolve
		 * against the embedded registry.  A "SOF-Firmware" override
		 * (see sof_fw_registry.c) wins over the requested name; it
		 * was validated against the same table when it was set.
		 */
		const char *base = name;
		const char *p;
		const struct port_fw_image *img = NULL;
		const char *ovr = port_fw_override_name();

		/* strrchr() is not visible through the shim headers; the
		 * scan is trivial and avoids the dependency entirely */
		for (p = name; *p; p++)
			if (*p == '/')
				base = p + 1;

		if (ovr) {
			img = port_fw_lookup(ovr);
			/* set_override() only accepts table names; keep the
			 * defensive check so a poisoned table never hands
			 * out a NULL data pointer below */
			if (!img) {
				port_log("fw: override '%s' vanished from registry, refusing '%s'",
					 ovr, name);
				port_kfree(f);
				return -ENOENT;
			}
		}
		if (!img)
			img = port_fw_lookup(base);
		if (!img) {
			port_log("fw: unknown firmware request '%s' (base '%s')",
				 name, base);
			port_kfree(f);
			return -ENOENT;
		}
		f->data = img->data;
		f->size = img->size;
		port_fw_mark_served(img->name);
		if (ovr)
			port_log("fw: serving override '%s' for request '%s' (%u bytes)",
				 img->name, name, f->size);
		else
			port_log("fw: serving '%s' for request '%s' (%u bytes)",
				 img->name, name, f->size);
	} else {
		port_log("fw: unknown firmware request '%s'", name);
		port_kfree(f);
		return -ENOENT;
	}
	f->priv = NULL;

	*fw = f;
	return 0;
}

extern "C" void port_release_firmware(const struct firmware *fw)
{
	if (fw)
		port_kfree(fw);
}

extern "C" int port_request_firmware_nowait(void *module, bool uevent, const char *name,
					    struct device *dev, gfp_t gfp, void *context,
					    void (*cont)(const struct firmware *fw, void *context))
{
	const struct firmware *fw = NULL;
	int ret = port_request_firmware(&fw, name, dev);

	(void)module;
	(void)uevent;
	(void)gfp;

	if (cont)
		cont(ret < 0 ? NULL : fw, context);
	return ret;
}

/* ------------------------------------------------------- coherent DMA */

/*
 * coherent DMA 分配登记表：md 对象不能丢（free 需要 complete+release）。
 * 使用方：每条 stream 的 BDL（本机 16 条）+ posbuf + trace/cl DMA（DEV_SG
 * 的 dma_alloc_noncontiguous 也落在这里）≈ 单次 probe 20 个以上，且
 * hda_dsp_stream_init 失败路径不回滚（pristine 行为），重试时槽位泄漏。
 * 实测 16 槽在 stream init 期间就爆表（Bdl#16 分配返回 NULL -> -12），
 * 扩到 128：两次完整 probe（含泄漏）也只用 ~40 槽。
 */
#define PORT_COHERENT_DMA_SLOTS	128

struct port_coherent_dma_ent {
	void *vaddr;
	IOBufferMemoryDescriptor *md;
};

static struct port_coherent_dma_ent g_coherent_dma[PORT_COHERENT_DMA_SLOTS];

static IOBufferMemoryDescriptor *port_coherent_dma_find(void *vaddr)
{
	unsigned int i;

	if (!vaddr)
		return NULL;
	for (i = 0; i < PORT_COHERENT_DMA_SLOTS; i++)
		if (g_coherent_dma[i].vaddr == vaddr)
			return g_coherent_dma[i].md;
	return NULL;
}

extern "C" void *port_dma_alloc_coherent(struct device *dev, size_t size,
					 dma_addr_t *addr, gfp_t flags)
{
	IOBufferMemoryDescriptor *md;
	void *vaddr;
	unsigned int i;

	(void)dev;
	(void)flags;

	if (!size)
		return NULL;

	/*
	 * 物理地址必须 < 4GB：IPC3 的 sof_ipc_pcm_params.buffer.phy_addr 是
	 * u32（页表地址发给固件会被截断），SOF/HD-A 的 DMA 也可寻址位宽有限。
	 * 此前 mask 用 0xffffffffffffffff，在高内存机器上会拿到 >4GB 的
	 * 页表/BDL（日志实测 bdl=0x1_f460_a000），固件按截断地址读页表 →
	 * host gateway 从错误地址 DMA → 环里有音频但 DSP SRAM 搜不到（无声）。
	 * Linux 走设备 DMA mask（x86 落在 <4GB DMA 区），这里对齐。
	 */
	md = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task,
			kIOMemoryPhysicallyContiguous | kIODirectionInOut,
			size, 0x00000000ffffffffULL);
	if (!md)
		return NULL;
	IOReturn pr = md->prepare(kIODirectionInOut);

	if (pr != kIOReturnSuccess) {
		md->release();
		return NULL;
	}

	vaddr = md->getBytesNoCopy();
	if (!vaddr) {
		md->complete(kIODirectionInOut);
		md->release();
		return NULL;
	}

	for (i = 0; i < PORT_COHERENT_DMA_SLOTS; i++) {
		if (!g_coherent_dma[i].vaddr)
			break;
	}
	if (i == PORT_COHERENT_DMA_SLOTS) {
		/* 登记表满：整块回滚，调用方拿到 NULL 走错误路径。
		 * fail_code=6 供 SOF-Win 诊断（1/2/4/5 已被其他路径占用）。 */
		port_dma_fail_size = (unsigned long)size;
		port_dma_fail_code = 6;
		port_log("coherent dma: table full (%d slots), size %lu",
			 PORT_COHERENT_DMA_SLOTS, (unsigned long)size);
		md->complete(kIODirectionInOut);
		md->release();
		return NULL;
	}

	g_coherent_dma[i].vaddr = vaddr;
	g_coherent_dma[i].md = md;

	{
		/* 一次性审计：确认 4GB 内约束真的生效（页表/BDL 都走这里） */
		dma_addr_t phys = (dma_addr_t)md->getPhysicalAddress();

		if (addr)
			*addr = phys;
		if (phys > 0xffffffffULL)
			port_log("coherent dma: PHYS > 4GB! phys=0x%llx size=%lu",
				 (unsigned long long)phys, (unsigned long)size);
		else if (i < 4 || size >= 0x800)
			port_log("coherent dma: phys=0x%llx size=%lu",
				 (unsigned long long)phys, (unsigned long)size);
	}
	return vaddr;
}

extern "C" void port_dma_free_coherent(struct device *dev, size_t size, void *cpu,
				       dma_addr_t addr)
{
	IOBufferMemoryDescriptor *md;
	unsigned int i;

	(void)dev;
	(void)size;
	(void)addr;

	if (!cpu)
		return;

	md = port_coherent_dma_find(cpu);
	if (!md)
		return;		/* 非本路径分配的指针，不动（防误释放） */

	for (i = 0; i < PORT_COHERENT_DMA_SLOTS; i++) {
		if (g_coherent_dma[i].vaddr == cpu) {
			g_coherent_dma[i].vaddr = NULL;
			g_coherent_dma[i].md = NULL;
			break;
		}
	}
	md->complete(kIODirectionInOut);
	md->release();
}

/* ------------------------------------------------------ snd_dma helpers */

extern "C" int port_snd_dma_alloc(int type, struct device *dev, size_t size,
				  struct snd_dma_buffer *dmab)
{
	IOBufferMemoryDescriptor *md;

	(void)type;
	(void)dev;

	if (!dmab || !size)
		return -EINVAL;

	md = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task,
			kIOMemoryPhysicallyContiguous | kIODirectionInOut,
			size, 0xffffffffffffffffULL);
	if (!md) {
		port_dma_fail_size = (unsigned long)size;
		port_dma_fail_code = 1;
		port_log("dma alloc: descriptor failed, size %lu", (unsigned long)size);
		return -ENOMEM;
	}
	IOReturn pr2 = md->prepare(kIODirectionInOut);

	if (pr2 != kIOReturnSuccess) {
		port_dma_fail_size = (unsigned long)size;
		port_dma_fail_code = (unsigned long)pr2;
		port_log("dma alloc: prepare failed 0x%x, size %lu", pr2, (unsigned long)size);
		md->release();
		return -ENOMEM;
	}

	dmab->area = (unsigned char *)md->getBytesNoCopy();
	dmab->addr = (dma_addr_t)md->getPhysicalAddress();
	dmab->bytes = size;
	dmab->private_data = md;
	return 0;
}

extern "C" void port_snd_dma_free(struct snd_dma_buffer *dmab)
{
	IOBufferMemoryDescriptor *md;

	if (!dmab || !dmab->private_data)
		return;

	md = (IOBufferMemoryDescriptor *)dmab->private_data;
	md->complete(kIODirectionInOut);
	md->release();
	dmab->area = NULL;
	dmab->addr = 0;
	dmab->bytes = 0;
	dmab->private_data = NULL;
}




/* ---------------------------------------------------------- clock provider */
/*
 * 最小时钟提供者（见 include/port/linux/clk-provider.h）：注册成功、消费
 * no-op。clk_lookup 只是记录，供 da7219 等驱动的清理路径判空/释放。
 */
struct clk {
	int reserved;
};

struct clk_lookup {
	struct clk_hw	*clk_hw;
	char		con_id[48];
};

extern "C" int clk_hw_register(struct device *dev, struct clk_hw *hw)
{
	if (!hw || !hw->init || !hw->init->name)
		return -EINVAL;
	(void)dev;

	hw->clk = (struct clk *)port_kzalloc(sizeof(*hw->clk), 0);
	if (!hw->clk)
		return -ENOMEM;
	return 0;
}

extern "C" void clk_hw_unregister(struct clk_hw *hw)
{
	if (hw && hw->clk) {
		port_kfree(hw->clk);
		hw->clk = NULL;
	}
}

extern "C" struct clk_lookup *clkdev_hw_create(struct clk_hw *hw,
					       const char *con_id,
					       const char *dev_fmt, ...)
{
	struct clk_lookup *cl;

	if (!hw || !con_id)
		return NULL;

	cl = (struct clk_lookup *)port_kzalloc(sizeof(*cl), 0);
	if (!cl)
		return NULL;

	cl->clk_hw = hw;
	snprintf(cl->con_id, sizeof(cl->con_id), "%s", con_id);
	(void)dev_fmt;
	return cl;
}

extern "C" void clkdev_drop(struct clk_lookup *cl)
{
	if (cl)
		port_kfree(cl);
}
