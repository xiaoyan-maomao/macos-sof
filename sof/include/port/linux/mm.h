/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * linux/mm.h shim：只服务 ALSA core 的 mmap 面（sound/core/pcm_native.c
 * 的 snd_pcm_mmap_data/fault 回调）。形状对齐上游 6.14：vm_area_struct
 * 带 vm_private_data，vm_fault 带内嵌匿名 const 结构（vma/gfp_mask/
 * pgoff/address/real_address），vm_fault_t 取值与 VM_FAULT_* 一致。
 */
#ifndef _PORT_LINUX_MM_H
#define _PORT_LINUX_MM_H
#include <linux/kernel.h>
struct page { int dummy; };
typedef unsigned long pgoff_t;	/* gfp_t 已在 kernel.h:83 定义，勿重复 */

struct vm_area_struct { int dummy;
	unsigned long vm_start; unsigned long vm_end; unsigned long vm_pgoff; unsigned long vm_page_prot;
	/* 上游：驱动挂 substream 的地方（snd_pcm_mmap 用它找回数据） */
	void *vm_private_data;
	const struct vm_operations_struct *vm_ops;
	/* 上游经 ACCESS_PRIVATE 包了一层（lockdep），端口直接用公开名 */
	unsigned long vm_flags; };

typedef unsigned int vm_fault_t;

/* 上游 include/linux/mm.h 的 VM_* 标志位取值 */
#define VM_READ		0x00000001
#define VM_WRITE	0x00000002
#define VM_EXEC		0x00000004
#define VM_SHARED	0x00000008
#define VM_IO           0x00004000
#define VM_DONTEXPAND	0x00040000
#define VM_DONTDUMP	0x04000000

enum vm_fault_reason {
	VM_FAULT_OOM            = (__force vm_fault_t)0x000001,
	VM_FAULT_SIGBUS         = (__force vm_fault_t)0x000002,
	VM_FAULT_MAJOR          = (__force vm_fault_t)0x000004,
	VM_FAULT_HWPOISON       = (__force vm_fault_t)0x000010,
	VM_FAULT_HWPOISON_LARGE = (__force vm_fault_t)0x000020,
	VM_FAULT_SIGSEGV        = (__force vm_fault_t)0x000040,
	VM_FAULT_NOPAGE         = (__force vm_fault_t)0x000100,
	VM_FAULT_LOCKED         = (__force vm_fault_t)0x000200,
	VM_FAULT_RETRY          = (__force vm_fault_t)0x000400,
	VM_FAULT_FALLBACK       = (__force vm_fault_t)0x000800,
	VM_FAULT_DONE_COW       = (__force vm_fault_t)0x001000,
	VM_FAULT_NEEDDSYNC      = (__force vm_fault_t)0x002000,
	VM_FAULT_COMPLETED      = (__force vm_fault_t)0x004000,
	VM_FAULT_HINDEX_MASK    = (__force vm_fault_t)0x0f0000,
};

#define VM_FAULT_ERROR (VM_FAULT_OOM | VM_FAULT_SIGBUS |		\
			VM_FAULT_SIGSEGV | VM_FAULT_HWPOISON |	\
			VM_FAULT_HWPOISON_LARGE | VM_FAULT_FALLBACK)

enum fault_flag {
	FAULT_FLAG_WRITE =		1 << 0,
	FAULT_FLAG_MKWRITE =		1 << 1,
	FAULT_FLAG_ALLOW_RETRY =	1 << 2,
	FAULT_FLAG_RETRY_NOWAIT = 	1 << 3,
	FAULT_FLAG_KILLABLE =		1 << 4,
	FAULT_FLAG_TRIED =		1 << 5,
	FAULT_FLAG_USER =		1 << 6,
	FAULT_FLAG_REMOTE =		1 << 7,
	FAULT_FLAG_INSTRUCTION =	1 << 8,
	FAULT_FLAG_ORIG_PTE_VALID =	1 << 9,
};

/* 上游 6.14 struct vm_fault：匿名 const 结构 + flags + pmd/pud 指针等 */
struct vm_fault {
	const struct {
		struct vm_area_struct *vma;	/* Target VMA */
		gfp_t gfp_mask;			/* gfp mask to be used for allocations */
		pgoff_t pgoff;			/* Logical page offset based on vma */
		unsigned long address;		/* Faulting virtual address - masked */
		unsigned long real_address;	/* Faulting virtual address - unmasked */
	};
	enum fault_flag flags;
	void *pmd;
	void *pud;
	void *ptl;
	void *page;
};

/* 上游 6.14 struct vm_operations_struct 摘录：pcm_native 只用到这四个 */
struct vm_operations_struct {
	void (*open)(struct vm_area_struct *area);
	void (*close)(struct vm_area_struct *area);
	vm_fault_t (*fault)(struct vm_fault *vmf);
	vm_fault_t (*page_mkwrite)(struct vm_fault *vmf);
};

/* macOS 无页引用计数：端口 struct page 是哑结构，no-op。
 * ⚠️ 注意：上游靠 get_page 防 fault 期间页被换出；kext 里页由
 * IOAudio 缓冲持有、不存在该竞争，no-op 安全。 */
static inline void get_page(struct page *page) { (void)page; }

static inline void vm_flags_set(struct vm_area_struct *vma,
				unsigned long flags)
{
	if (!vma)
		return;
	vma->vm_flags |= flags;
}

/* 上游 pgtable 原型位：端口 vm_page_prot 只是普通 ulong，直通 */
#define pgprot_writecombine(prot)	(prot)
#define vm_get_page_prot(flags)		(0UL)

/* 上游 vmap 面：sg fallback（DEV_SG 的多页链）在端口上走不到——
 * snd_dma_sg_alloc 先降级成 DEV 且 coherent 恒成功。这里显式失败，
 * 一旦真走到（意味着 coherent 分配已失败）就老实报 -ENOMEM，
 * 不要用假指针骗过调用方。
 * ⚠️ 空指针风险：vmap 返回 NULL 时调用方已判空走 error 路径。 */
#define VM_MAP				0
#define PAGE_KERNEL			0
static inline void *vmap(struct page **pages, unsigned int count,
			 unsigned long flags, unsigned long prot)
{
	(void)pages; (void)count; (void)flags; (void)prot;
	return NULL;
}
static inline void vunmap(const void *addr) { (void)addr; }
static inline int vm_map_pages(struct vm_area_struct *vma,
			       struct page **pages, unsigned long num_pages)
{
	(void)vma; (void)pages; (void)num_pages;
	return -ENODEV;
}

#endif