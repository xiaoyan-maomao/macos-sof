/* SPDX-License-Identifier: GPL-2.0 */
/*
 * port_acpi_tables.cpp - acpi_get_table()/acpi_put_table() 的 macOS IOKit 实现。
 *
 * 上游 intel-nhlt.c 对 OS 的唯一依赖就是这两个函数（include/linux/acpi.h）。
 * Linux 里它们由 ACPI CA 完成；macOS kext 没有等价公开接口，这里用两条路径：
 *
 *   1) 弱导入 AppleACPIPlatform 内嵌 ACPICA 的 AcpiGetTable()——实测本机
 *      BootKernelExtensions.kc 里存在 _AcpiGetTable（Apple 把 ACPICA 链进了
 *      内核集合）。ACPICA 返回的是它的持久表缓存，acpi_put_table() 对这类
 *      表必须保持 no-op：Apple 的构建没有 AcpiPutTable 符号，而缓存映射
 *      释放后重复 intel_nhlt_init() 会拿到已释放内存（野指针）。
 *   2) 回退：RSDP 物理扫描（0xE0000-0xFFFFF 与 EBDA，Linux 开机扫的同两段）
 *      -> XSDT/RSDT 遍历 -> 逐项映射、验证签名与校验和 -> 拷贝整表。
 *      该路径返回本 kext 的私有拷贝，acpi_put_table() 负责释放。
 *
 * 两条路径的产出都登记在固定大小的登记表里：owned=false 表示 ACPICA 持久
 * 缓存（put 不释放），owned=true 表示私有拷贝（put 时 IOFree）。
 * 调用点只有 probe/teardown 链（单线程），不做加锁。
 */

#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOService.h>

#include <sofhost/port_host.h>

extern "C" {
#include <linux/acpi.h>
#include <linux/kernel.h>
}

#include <string.h>

/*
 * AppleACPIPlatform 内嵌 ACPICA 的表接口（弱导入）。
 * 二进制 ABI 与上游 ACPICA 一致：返回 ACPI_STATUS(=u32)，0 为成功。
 * 符号缺失时 kxld 将其置 NULL，走 RSDP 扫描回退路径。
 * 注意：Apple 的构建没有导出 AcpiPutTable（实测 BootKernelExtensions.kc
 * 无该符号），因此不需要也无法声明它。
 */
extern "C" unsigned int AcpiGetTable(char *signature, unsigned int instance,
				     struct acpi_table_header **out_table)
	__attribute__((weak_import));

/* ------------------------------------------------------------------ 登记表 */

#define PORT_ACPI_TABLE_SLOTS	4

struct port_acpi_table_ent {
	void	*tbl;
	u32	size;
	bool	owned;	/* true: 本 kext 的拷贝，put 时 IOFree */
};

static struct port_acpi_table_ent g_port_acpi_tables[PORT_ACPI_TABLE_SLOTS];

static struct port_acpi_table_ent *port_tab_find(const void *tbl)
{
	int i;

	if (!tbl)
		return NULL;
	for (i = 0; i < PORT_ACPI_TABLE_SLOTS; i++)
		if (g_port_acpi_tables[i].tbl == tbl)
			return &g_port_acpi_tables[i];
	return NULL;
}

static struct port_acpi_table_ent *port_tab_add(void *tbl, u32 size, bool owned)
{
	int i;

	for (i = 0; i < PORT_ACPI_TABLE_SLOTS; i++) {
		if (g_port_acpi_tables[i].tbl == tbl)
			return &g_port_acpi_tables[i];	/* 重复登记复用 */
	}
	for (i = 0; i < PORT_ACPI_TABLE_SLOTS; i++) {
		if (!g_port_acpi_tables[i].tbl) {
			g_port_acpi_tables[i].tbl = tbl;
			g_port_acpi_tables[i].size = size;
			g_port_acpi_tables[i].owned = owned;
			return &g_port_acpi_tables[i];
		}
	}
	return NULL;	/* 槽满：调用方放弃本次表引用 */
}

/* ------------------------------------------------------- 物理内存映射拷贝 */

static int port_phys_copy(u64 phys, u32 len, void *dst)
{
	IOMemoryDescriptor *md;
	IOMemoryMap *map;
	bool ok = false;

	if (!phys || !len || !dst || len > (16u << 20))
		return -1;

	md = IOMemoryDescriptor::withPhysicalAddress((IOPhysicalAddress)phys,
						     len,
						     kIODirectionIn |
						     kIOMemoryMapperNone);
	if (!md)
		return -1;

	map = md->map();
	if (map) {
		void *v = (void *)map->getVirtualAddress();

		if (v) {
			memcpy(dst, v, len);
			ok = true;
		}
		map->release();
	}
	md->release();
	return ok ? 0 : -1;
}

static u8 port_checksum(const void *p, u32 len)
{
	const u8 *q = (const u8 *)p;
	u8 sum = 0;
	u32 i;

	for (i = 0; i < len; i++)
		sum += q[i];
	return sum;
}

/* --------------------------------------------------------------- RSDP 扫描 */

struct port_rsdp {
	char signature[8];	/* "RSD PTR " */
	u8 checksum;
	char oem_id[6];
	u8 revision;
	u32 rsdt_address;
	u32 length;
	u64 xsdt_address;
	u8 extended_checksum;
	u8 reserved[3];
} __packed;

static void *iomem_alloc(size_t size)
{
	void *p = IOMalloc(size);

	return p;
}

/* 在一段物理内存拷贝里找 RSD PTR；返回相对拷贝的偏移，找不到返回 size */
static u32 port_rsdp_offset(const u8 *area, u32 size)
{
	u32 off;

	for (off = 0; off + sizeof(struct port_rsdp) <= size; off += 16) {
		struct port_rsdp *r = (struct port_rsdp *)(area + off);

		if (memcmp(r->signature, "RSD PTR ", 8) != 0)
			continue;
		if (port_checksum(r, 20) != 0)		/* v1 校验和 */
			continue;
		if (r->revision >= 2) {
			if (r->length < sizeof(struct port_rsdp) ||
			    r->length > size - off ||
			    port_checksum(r, r->length) != 0)
				continue;
		}
		return off;
	}
	return size;
}

/* ----------------------------------------------------- XSDT/RSDT 表遍历 */

#define PORT_ACPI_TABLE_MAX	(64 * 1024)

/*
 * 遍历 RSDT(4 字节条目)/XSDT(8 字节条目)，找第 instance 个签名为 sig 的表，
 * 校验和通过后整表拷出。返回私有拷贝（调用方用 IOMalloc 语义持有）。
 */
static struct acpi_table_header *port_sdt_find_table(u64 sdt_phys, u8 entry_size,
						     const char *sig, u32 instance)
{
	struct acpi_table_header hdr;
	struct acpi_table_header *copy = NULL;
	u8 *sdt;
	u32 sdt_len, n, i;
	u32 inst = 0;

	if (!sdt_phys || (entry_size != 4 && entry_size != 8))
		return NULL;

	if (port_phys_copy(sdt_phys, sizeof(hdr), &hdr))
		return NULL;
	if (hdr.length < sizeof(hdr) || hdr.length > PORT_ACPI_TABLE_MAX)
		return NULL;
	sdt_len = hdr.length;

	sdt = (u8 *)iomem_alloc(sdt_len);
	if (!sdt)
		return NULL;
	if (port_phys_copy(sdt_phys, sdt_len, sdt))
		goto out;
	if (port_checksum(sdt, sdt_len) != 0) {
		port_log("acpi: %s root table checksum bad, skipping scan\n",
			 (const char *)hdr.signature);
		goto out;
	}

	n = (sdt_len - sizeof(hdr)) / entry_size;
	for (i = 0; i < n; i++) {
		u64 entry_phys;
		struct acpi_table_header th;
		u32 tlen;

		if (entry_size == 8)
			memcpy(&entry_phys, sdt + sizeof(hdr) + i * 8, 8);
		else {
			u32 v;

			memcpy(&v, sdt + sizeof(hdr) + i * 4, 4);
			entry_phys = v;
		}
		if (!entry_phys)
			continue;

		/* 只取头部 8 字节判签名与长度，避免为不相关表做整表映射 */
		if (port_phys_copy(entry_phys, 8, &th))
			continue;
		if (memcmp(th.signature, sig, 4) != 0)
			continue;
		tlen = th.length;
		if (tlen < sizeof(th) || tlen > PORT_ACPI_TABLE_MAX)
			continue;

		if (inst++ < instance)
			continue;

		copy = (struct acpi_table_header *)iomem_alloc(tlen);
		if (!copy)
			break;
		if (port_phys_copy(entry_phys, tlen, copy)) {
			IOFree(copy, tlen);
			copy = NULL;
			break;
		}
		if (port_checksum(copy, tlen) != 0) {
			port_log("acpi: %s table checksum bad at phys 0x%llx\n",
				 sig, (unsigned long long)entry_phys);
			IOFree(copy, tlen);
			copy = NULL;
			break;
		}
		port_log("acpi: table %.4s #%u via RSDP scan at phys 0x%llx (%u bytes)\n",
			 sig, (unsigned)(inst - 1),
			 (unsigned long long)entry_phys, tlen);
		break;
	}
out:
	IOFree(sdt, sdt_len);
	return copy;
}

/* Linux 开机扫的两段：EBDA（0x40E 段地址）与 0xE0000-0xFFFFF */
static struct acpi_table_header *port_rsdp_find_table(const char *sig, u32 instance)
{
	u16 ebda_seg = 0;
	struct acpi_table_header *found = NULL;
	u8 *area;
	u32 off;

	area = (u8 *)iomem_alloc(0x20000);
	if (!area)
		return NULL;

	/* 0xE0000-0xFFFFF（128KB）*/
	if (port_phys_copy(0xE0000, 0x20000, area) == 0) {
		off = port_rsdp_offset(area, 0x20000);
		if (off < 0x20000) {
			struct port_rsdp *rsdp =
				(struct port_rsdp *)(area + off);

			if (rsdp->revision >= 2 && rsdp->xsdt_address)
				found = port_sdt_find_table(rsdp->xsdt_address,
							    8, sig, instance);
			if (!found && rsdp->rsdt_address)
				found = port_sdt_find_table(rsdp->rsdt_address,
							    4, sig, instance);
		}
	}

	/* EBDA（最多 1KB）*/
	if (!found &&
	    port_phys_copy(0x40E, sizeof(ebda_seg), &ebda_seg) == 0 &&
	    ebda_seg >= 0x8000 && ebda_seg < 0xa000) {
		u64 ebda_phys = (u64)ebda_seg << 4;

		if (port_phys_copy(ebda_phys, 0x400, area) == 0) {
			off = port_rsdp_offset(area, 0x400);
			if (off < 0x400) {
				struct port_rsdp *rsdp =
					(struct port_rsdp *)(area + off);

				if (rsdp->revision >= 2 && rsdp->xsdt_address)
					found = port_sdt_find_table(rsdp->xsdt_address,
								    8, sig, instance);
				if (!found && rsdp->rsdt_address)
					found = port_sdt_find_table(rsdp->rsdt_address,
								    4, sig, instance);
			}
		}
	}

	IOFree(area, 0x20000);
	return found;
}

/* ------------------------------------------------------------------- 接口 */

extern "C" acpi_status acpi_get_table(const char *signature, u32 instance,
				      struct acpi_table_header **out_table)
{
	struct acpi_table_header *hdr = NULL;

	if (!signature || !out_table)
		return AE_ERROR;
	*out_table = NULL;

	/* 1) ACPICA（弱导入；符号缺失时为 NULL，走回退路径） */
	if (AcpiGetTable) {
		unsigned int st =
			AcpiGetTable((char *)signature, instance, &hdr);

		if (st == 0 && hdr) {
			u32 len = hdr->length;

			if (len >= sizeof(struct acpi_table_header) &&
			    len <= PORT_ACPI_TABLE_MAX &&
			    port_tab_add(hdr, len, false)) {
				*out_table = hdr;
				port_log("acpi: table %.4s #%u via ACPICA (%u bytes)\n",
					 signature, instance, len);
				return AE_OK;
			}
			return AE_ERROR;
		}
	}

	/* 2) RSDP 物理扫描 */
	hdr = port_rsdp_find_table(signature, instance);
	if (hdr && port_tab_add(hdr, hdr->length, true)) {
		*out_table = hdr;
		return AE_OK;
	}
	if (hdr) {
		IOFree(hdr, hdr->length);	/* 登记槽满，无法交付 */
		return AE_ERROR;
	}

	return AE_ERROR;
}

extern "C" void acpi_put_table(struct acpi_table_header *table)
{
	struct port_acpi_table_ent *e;

	if (!table)
		return;
	e = port_tab_find(table);
	if (!e)
		return;		/* 非本模块交付的指针，不动（防误释放） */

	if (e->owned) {
		IOFree(table, e->size);
		e->tbl = NULL;
		e->size = 0;
		e->owned = false;
	}
	/*
	 * owned=false 的 ACPICA 持久缓存不释放：Apple 的构建没有导出
	 * AcpiPutTable（实测 BootKernelExtensions.kc 无该符号），且缓存
	 * 映射必须保持有效供后续 intel_nhlt_init() 复用。
	 */
}
