/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * struct pci_dev and the PCI API, mapped onto IOPCIDevice.
 *
 * The ported driver calls pci_read_config_*(), pci_ioremap_bar() and
 * pci_alloc_irq_vectors(); all of those end up in port_compat.c which talks to
 * the IOPCIDevice the kext matched.
 */

#ifndef __PORT_LINUX_PCI_H__
#define __PORT_LINUX_PCI_H__

#include "kernel.h"
#include "device.h"

#define PCI_ANY_ID		(~0)
#define PCI_VENDOR_ID		0x00
#define PCI_DEVICE_ID		0x02
#define PCI_COMMAND		0x04
#define PCI_REVISION_ID		0x08
#define PCI_CLASS_REVISION	0x08
#define PCI_SUBSYSTEM_VENDOR_ID	0x2c
#define PCI_SUBSYSTEM_ID	0x2e
#define PCI_CLASS_MULTIMEDIA_AUDIO	0x0401
#define PCI_CLASS_MULTIMEDIA_HD_AUDIO	0x0403

struct pci_bus { int dummy; };

struct pci_dev {
	struct device	dev;
	unsigned short	vendor;
	unsigned short	device;
	unsigned short	subsystem_vendor;
	unsigned short	subsystem_device;
#ifdef __cplusplus
	unsigned int	pci_class;
#else
	unsigned int	class;
#endif
	unsigned char	revision;
	unsigned int	irq;
	unsigned int	devfn;
	struct pci_bus	*bus;
	void		*iodevice;	/* IOPCIDevice * */
	void		*irq_src;	/* registered interrupt source */
	unsigned int	irq_vector_count;
	int		irq_vector_base;
};


struct pci_device_id {
	unsigned int	vendor;
	unsigned int	device;
	unsigned int	subvendor;
	unsigned int	subdevice;
	unsigned long	driver_data;
};

#define PCI_DEVICE(v, d) { .vendor = (v), .device = (d), }
#define PCI_DEVICE_DATA(v, d, data) { .vendor = (v), .device = (d), .driver_data = (unsigned long)(data), }
#define PCI_DEVICE_SUB(v, d, sv, sd) { .vendor = (v), .device = (d), .subvendor = (sv), .subdevice = (sd), }
#define PCI_DEVICE_ID_ANY	0

int port_pci_read_config_byte(struct pci_dev *pci, int where, u8 *val);
int port_pci_read_config_word(struct pci_dev *pci, int where, u16 *val);
int port_pci_read_config_dword(struct pci_dev *pci, int where, u32 *val);
int port_pci_write_config_byte(struct pci_dev *pci, int where, u8 val);
int port_pci_write_config_word(struct pci_dev *pci, int where, u16 val);
int port_pci_write_config_dword(struct pci_dev *pci, int where, u32 val);

#define pci_read_config_byte(p, w, v)	port_pci_read_config_byte((p), (w), (v))
#define pci_read_config_word(p, w, v)	port_pci_read_config_word((p), (w), (v))
#define pci_read_config_dword(p, w, v)	port_pci_read_config_dword((p), (w), (v))
#define pci_write_config_byte(p, w, v)	port_pci_write_config_byte((p), (w), (v))
#define pci_write_config_word(p, w, v)	port_pci_write_config_word((p), (w), (v))
#define pci_write_config_dword(p, w, v)	port_pci_write_config_dword((p), (w), (v))

#define pci_dev_id(p)	((((u32)(p)->device) << 16) | (p)->vendor)
#define pci_name(p)	("pci-sst-audio")
/* managed PCI helpers: the IOKit map/enable already happened in port_pci_map */
static inline int pcim_enable_device(struct pci_dev *p) { (void)p; return 0; }
static inline int pcim_request_all_regions(struct pci_dev *p, const char *n)
{ (void)p; (void)n; return 0; }
#define pci_set_drvdata(p, d)	dev_set_drvdata(&(p)->dev, d)
#define pci_get_drvdata(p)	dev_get_drvdata(&(p)->dev)
#define to_pci_dev(d)	container_of(d, struct pci_dev, dev)

u64 port_pci_resource_start(struct pci_dev *pci, int bar);
u64 port_pci_resource_len(struct pci_dev *pci, int bar);
void *port_pci_ioremap_bar(struct pci_dev *pci, int bar);
void port_pci_iounmap(struct pci_dev *pci, void *addr);
void port_pci_iounmap_all(void);

#define pci_resource_start(p, b)	port_pci_resource_start((p), (b))
#define pci_resource_len(p, b)		port_pci_resource_len((p), (b))
#define pci_ioremap_bar(p, b)		port_pci_ioremap_bar((p), (b))
#define pci_iounmap(p, a)		port_pci_iounmap((p), (a))
#define pcim_iomap(...)			NULL

static inline int pci_enable_device(struct pci_dev *pci) { (void)pci; return 0; }
static inline void pci_disable_device(struct pci_dev *pci) { (void)pci; }
static inline void pci_set_master(struct pci_dev *pci) { (void)pci; }
static inline void pci_clear_master(struct pci_dev *pci) { (void)pci; }
static inline int pci_request_regions(struct pci_dev *pci, const char *n) { (void)pci; (void)n; return 0; }
static inline void pci_release_regions(struct pci_dev *pci) { (void)pci; }
static inline int pci_save_state(struct pci_dev *pci) { (void)pci; return 0; }
static inline int pci_restore_state(struct pci_dev *pci) { (void)pci; return 0; }
static inline void pci_set_power_state(struct pci_dev *pci, int s) { (void)pci; (void)s; }
static inline int pci_enable_wake(struct pci_dev *pci, int s, bool e) { (void)pci; (void)s; (void)e; return 0; }

int port_pci_alloc_irq_vectors(struct pci_dev *pci, unsigned int min, unsigned int max, int msi);
void port_pci_free_irq_vectors(struct pci_dev *pci);
unsigned int port_pci_irq_vector(struct pci_dev *pci, unsigned int nr);

#define PCI_IRQ_MSI	1
#define PCI_IRQ_LEGACY	2
#define PCI_IRQ_ALL_TYPES 3
#define pci_alloc_irq_vectors(p, mn, mx, f)	port_pci_alloc_irq_vectors((p), (mn), (mx), (f))
#define pci_free_irq_vectors(p)			port_pci_free_irq_vectors(p)
#define pci_irq_vector(p, n)			port_pci_irq_vector((p), (n))
#define pci_irq_get_affinity(p, n)		((const void *)NULL)

static inline int dma_set_mask_and_coherent(struct device *dev, u64 mask)
{
	if (dev)
		dev->coherent_dma_mask = mask;
	return 0;
}
static inline int dma_set_mask(struct device *dev, u64 mask) { return dma_set_mask_and_coherent(dev, mask); }
static inline int dma_set_coherent_mask(struct device *dev, u64 mask) { return dma_set_mask_and_coherent(dev, mask); }
static inline void dma_set_max_seg_size(struct device *dev, unsigned int size) { (void)dev; (void)size; }
#define DMA_BIT_MASK(n)	(((n) == 64) ? ~0ULL : ((1ULL << (n)) - 1))

#endif /* __PORT_LINUX_PCI_H__ */
