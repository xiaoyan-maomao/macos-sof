#ifndef __PORT_LINUX_DMA_MAPPING_H__
#include <linux/dma-direction.h>
#define __PORT_LINUX_DMA_MAPPING_H__
#include "kernel.h"
#include "device.h"

enum dma_transfer_direction { DMA_MEM_TO_DEV, DMA_DEV_TO_MEM };

void *port_dma_alloc_coherent(struct device *dev, size_t size, dma_addr_t *addr, gfp_t flags);
void port_dma_free_coherent(struct device *dev, size_t size, void *cpu, dma_addr_t addr);
static inline dma_addr_t port_dma_map_single(struct device *dev, void *p, size_t s, int d) { (void)dev; (void)s; (void)d; return (dma_addr_t)(unsigned long)p; }
static inline void port_dma_unmap_single(struct device *dev, dma_addr_t a, size_t s, int d) { (void)dev; (void)a; (void)s; (void)d; }
static inline void dma_sync_single_for_cpu(struct device *d, dma_addr_t a, size_t s, int dir) { (void)d; (void)a; (void)s; (void)dir; }
static inline void dma_sync_single_for_device(struct device *d, dma_addr_t a, size_t s, int dir) { (void)d; (void)a; (void)s; (void)dir; }
static inline int dma_mapping_error(struct device *d, dma_addr_t a) { (void)d; return a == 0; }

#define dma_alloc_coherent(d, s, a, f)	port_dma_alloc_coherent((d), (s), (a), (f))
#define dma_free_coherent(d, s, c, a)	port_dma_free_coherent((d), (s), (c), (a))
#define dmam_alloc_coherent(d, s, a, f)	port_dma_alloc_coherent((d), (s), (a), (f))
#define dmam_free_coherent(d, s, c, a)	port_dma_free_coherent((d), (s), (c), (a))
#define dma_map_single(d, p, s, dir)	port_dma_map_single((d), (p), (s), (dir))
#define dma_unmap_single(d, a, s, dir)	port_dma_unmap_single((d), (a), (s), (dir))

/* mmap 面：端口无用户态 mmap 设备页的机制，恒 0 成功（mmap 只在
 * user space 有 /dev 节点时被调用，IOKit 路径不走这里）。 */
#define dma_mmap_coherent(d, v, c, a, s)	(0)
#define dma_mmap_wc(d, v, c, a, s)		(0)
#define dma_mmap_pages(d, v, s, p)		(0)
#define dma_mmap_noncontiguous(d, v, s, sgt)	(0)

/* WC：x86 端口不区分 write-combine（IOKit 分配的方向属性已够用） */
#define dma_alloc_wc(d, s, a, f)	port_dma_alloc_coherent((d), (s), (a), (f))
#define dma_free_wc(d, s, c, a)		port_dma_free_coherent((d), (s), (c), (a))

/* noncoherent：端口上与 coherent 同实现（x86 无非一致 DMA 域） */
#define dma_alloc_noncoherent(d, s, a, dir, f) \
	port_dma_alloc_coherent((d), (s), (a), (f))
#define dma_free_noncoherent(d, s, c, a, dir) \
	port_dma_free_coherent((d), (s), (c), (a))

/* 上游 dma-mapping.h：需要 CPU 侧同步的域判定。端口单域恒不需要。 */
static inline int dma_need_sync(struct device *dev, dma_addr_t addr)
{
	(void)dev; (void)addr;
	return 0;
}

/* vmap-range 维护：端口无 highmem/别名缓存域，no-op */
#define invalidate_kernel_vmap_range(a, s)	do { } while (0)
#define flush_kernel_vmap_range(a, s)		do { } while (0)

/* sg 表同步：单条目直映射，无独立 IOMMU 域，no-op */
#define dma_sync_sgtable_for_cpu(d, sgt, dir) \
	do { (void)(d); (void)(sgt); (void)(dir); } while (0)
#define dma_sync_sgtable_for_device(d, sgt, dir) \
	do { (void)(d); (void)(sgt); (void)(dir); } while (0)
#define dma_map_sgtable(d, sgt, dir, attrs)	(0)
#define dma_unmap_sgtable(d, sgt, dir, attrs)	do { } while (0)

/*
 * 非连续分配：端口实现为"单段 coherent + 单条目 sg_table 包装"。
 * 返回调用方私有的 sg_table*（memalloc.c 存进 dmab->private_data）。
 * ⚠️ 空指针风险：分配失败时返回 NULL，调用方（memalloc.c 的
 * snd_dma_noncontig_alloc）已判空走 -ENOMEM。
 */
static inline struct sg_table *
dma_alloc_noncontiguous(struct device *dev, size_t size,
			enum dma_data_direction dir, gfp_t flags,
			unsigned long attrs)
{
	struct sg_table *sgt;
	void *cpu;
	dma_addr_t addr;

	(void)dir; (void)attrs;
	sgt = (struct sg_table *)kzalloc(sizeof(*sgt), GFP_KERNEL);
	if (!sgt)
		return NULL;
	sgt->sgl = (struct scatterlist *)
		   kzalloc(sizeof(*sgt->sgl), GFP_KERNEL);
	if (!sgt->sgl) {
		kfree(sgt);
		return NULL;
	}
	cpu = port_dma_alloc_coherent(dev, size, &addr, flags);
	if (!cpu) {
		kfree(sgt->sgl);
		kfree(sgt);
		return NULL;
	}
	sgt->sgl->dma_address = addr;
	sgt->sgl->length = (unsigned int)size;
	sgt->nents = sgt->orig_nents = 1;
	return sgt;
}

static inline void dma_free_noncontiguous(struct device *dev, size_t size,
					  struct sg_table *sgt,
					  enum dma_data_direction dir)
{
	if (!sgt || !sgt->sgl)
		return;
	port_dma_free_coherent(dev, size,
			       (void *)(unsigned long)sgt->sgl->dma_address,
			       sgt->sgl->dma_address);
	kfree(sgt->sgl);
	kfree(sgt);
}

/* vmap 非连续缓冲：端口 dma 地址即 CPU 地址（port_dma_map_single 同一
 * 语义），直接还原指针。空表返回 NULL。 */
static inline void *dma_vmap_noncontiguous(struct device *dev, size_t size,
					   struct sg_table *sgt)
{
	(void)dev; (void)size;
	if (!sgt || !sgt->sgl)
		return NULL;
	return (void *)(unsigned long)sgt->sgl->dma_address;
}

static inline void dma_vunmap_noncontiguous(struct device *dev, void *vaddr)
{
	(void)dev; (void)vaddr;	/* 无独立 vmap 区可释放 */
}
#endif
