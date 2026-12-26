#ifndef __PORT_LINUX_DMAENGINE_H__
#define __PORT_LINUX_DMAENGINE_H__
#include "kernel.h"
typedef int dma_cookie_t;
enum dma_transfer_direction { DMA_MEM_TO_MEM = 0, DMA_MEM_TO_DEV, DMA_DEV_TO_MEM, DMA_DEV_TO_DEV };
enum dma_slave_buswidth {
	DMA_SLAVE_BUSWIDTH_UNDEFINED = 0,
	DMA_SLAVE_BUSWIDTH_1_BYTE,
	DMA_SLAVE_BUSWIDTH_2_BYTES,
	DMA_SLAVE_BUSWIDTH_3_BYTES,
	DMA_SLAVE_BUSWIDTH_4_BYTES,
	DMA_SLAVE_BUSWIDTH_8_BYTES,
};
struct dma_chan;
typedef bool (*dma_filter_fn)(struct dma_chan *chan, void *filter_param);
struct dma_device;
struct dma_slave_config { int direction; unsigned int src_addr_width; unsigned int dst_addr_width; };
struct dma_async_tx_descriptor;
static inline int dmaengine_slave_config(struct dma_chan *c, struct dma_slave_config *cfg) { (void)c; (void)cfg; return -ENODEV; }
static inline struct dma_chan *dma_request_chan(struct device *d, const char *n) { (void)d; (void)n; return NULL; }
static inline void dma_release_channel(struct dma_chan *c) { (void)c; }
#endif
