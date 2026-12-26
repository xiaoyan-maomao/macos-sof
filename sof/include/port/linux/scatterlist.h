/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * linux/scatterlist.h shim。
 *
 * 端口 DMA 模型：port_dma_alloc_coherent 一次给出"单段连续缓冲"，
 * 所以这里的 sg_table 恒为单条目（sgl[0] 指向整块缓冲）。上游
 * snd_dma_sg_alloc 对 DEV_SG 先降级成 DEV 走 coherent 分配，成功就
 * 直接返回——fallback（多页链）只在 coherent 失败时才走到，端口上
 * 未启用路径按显式失败处理（见 vmap 返回 NULL 的注释）。
 */
#ifndef _PORT_LINUX_SCATTERLIST_H_H
#define _PORT_LINUX_SCATTERLIST_H_H
#include <linux/types.h>
#include <linux/dma-direction.h>
#include <linux/mm.h>

struct page;

struct scatterlist {
	unsigned long	page_link;
	unsigned int	offset;
	unsigned int	length;
	dma_addr_t	dma_address;
};

struct sg_table {
	struct scatterlist *sgl;	/* 单条目：整块缓冲 */
	unsigned int nents;
	unsigned int orig_nents;
};

#define sg_dma_address(sg)	((sg)->dma_address)
#define sg_dma_len(sg)		((sg)->length)

/* ---- 表构造/释放 ---- */
static inline void sg_free_table(struct sg_table *sgt)
{
	if (!sgt)
		return;
	kfree(sgt->sgl);
	sgt->sgl = NULL;
	sgt->nents = sgt->orig_nents = 0;
}

static inline int sg_alloc_table(struct sg_table *sgt, unsigned int nents,
				 gfp_t gfp_mask)
{
	if (!sgt || nents == 0)
		return -EINVAL;
	sgt->sgl = (struct scatterlist *)
		   kzalloc(sizeof(*sgt->sgl) * nents, gfp_mask);
	if (!sgt->sgl) {
		sgt->nents = sgt->orig_nents = 0;
		return -ENOMEM;
	}
	sgt->nents = nents;
	sgt->orig_nents = nents;
	return 0;
}

/* 编译面：fallback（snd_dma_sg_fallback_alloc）在端口上走不到
 * （DEV_SG 先降级 DEV 且 coherent 恒成功），失败返回 -ENOMEM。 */
static inline int sg_alloc_table_from_pages(struct sg_table *sgt,
					    struct page **pages,
					    unsigned int nchunks,
					    unsigned long offset,
					    unsigned long size,
					    gfp_t gfp_mask)
{
	(void)pages; (void)nchunks; (void)offset; (void)size; (void)gfp_mask;
	if (!sgt)
		return -EINVAL;
	return -ENOMEM;
}

static inline void sg_init_one(struct scatterlist *sg, const void *buf,
			       unsigned int buflen)
{
	if (!sg)
		return;
	sg->page_link = 0;
	sg->offset = 0;
	sg->length = buflen;
	sg->dma_address = (dma_addr_t)(unsigned long)buf;
}

/* ---- 页迭代器：单条目表上的平凡遍历 ---- */
struct sg_page_iter {
	struct scatterlist *sg;
	unsigned int sg_pgoffset;
	unsigned long nents;
	unsigned long current_pg;
};

struct sg_dma_page_iter {
	struct sg_page_iter base;
};

static inline void __sg_page_iter_start(struct sg_page_iter *piter,
					struct scatterlist *sgl,
					unsigned long nents,
					unsigned long pgoffset)
{
	if (!piter)
		return;
	piter->sg = pgoffset < nents ? sgl : NULL;
	piter->nents = nents;
	piter->current_pg = pgoffset;
	piter->sg_pgoffset = pgoffset;
}

static inline int __sg_page_iter_next(struct sg_page_iter *piter)
{
	if (!piter || !piter->sg)
		return 0;
	if (++piter->sg_pgoffset >= piter->nents) {
		piter->sg = NULL;
		return 0;
	}
	return 1;
}

static inline int __sg_page_iter_dma_next(struct sg_dma_page_iter *diter)
{
	return diter ? __sg_page_iter_next(&diter->base) : 0;
}

static inline dma_addr_t sg_page_iter_dma_address(struct sg_dma_page_iter *diter)
{
	struct sg_page_iter *piter = diter ? &diter->base : NULL;

	if (!piter || !piter->sg)
		return 0;
	return piter->sg->dma_address + (piter->sg_pgoffset << PAGE_SHIFT);
}

/* 仅 NONCONTIG 类型用到（SOF 未用）；返回调用方私有的页句柄。 */
static inline struct page *sg_page_iter_page(struct sg_page_iter *piter)
{
	if (!piter || !piter->sg)
		return NULL;
	return (struct page *)(unsigned long)(piter->sg->dma_address +
					      (piter->sg_pgoffset << PAGE_SHIFT));
}

#endif /* _PORT_LINUX_SCATTERLIST_H_H */