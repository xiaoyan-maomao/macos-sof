/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * port_host.h - the only host-side (macOS/IOKit) API the IOAudio glue needs.
 *
 * Everything else in the driver is the ported Linux SOF/ASoC core (src/port),
 * which talks to the platform exclusively through its own shim layer
 * (include/port/linux, include/port/sound) implemented in port_compat.cpp and
 * sof_iokit.cpp.  This header therefore contains exactly two things:
 *
 *   1. the DMA ring allocator used by the IOAudio engine buffers
 *      (physically contiguous < 4 GiB memory, a hard requirement of the
 *      DSP's 32-bit page tables -- IOKit is the only way to get it);
 *   2. the ES8336 presence diagnostics and the generic ALSA-kcontrol mixer
 *      bridge used by the IOAudio volume/mute handlers.
 *
 * All codec register programming lives in the ported upstream ASoC codec
 * driver (src/port/asoc/es8316.c); the host glue never touches codec
 * registers directly.  Volume/mute requests are routed through the control
 * put() callbacks of the ASoC card the ported driver registered.
 */

#ifndef __PORT_HOST_H__
#define __PORT_HOST_H__

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <sys/errno.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef SOF_UNUSED
#define SOF_UNUSED(x)			((void)(x))
#endif

/* the ported core's ring buffer logger; declared here so the IOAudio glue
 * does not have to include the whole linux-shim header stack */
void port_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#define sof_info(fmt, ...)	port_log(fmt, ##__VA_ARGS__)
#define sof_warn(fmt, ...)	port_log("warning: " fmt, ##__VA_ARGS__)
#define sof_err(fmt, ...)	port_log("error: " fmt, ##__VA_ARGS__)

/* -------------------------------------------------------------- DMA ring */

/* A physically contiguous, < 4 GiB DMA buffer (IOBufferMemoryDescriptor). */
typedef struct sof_dma_buf {
	void		*md;		/* IOKit IOBufferMemoryDescriptor   */
	void		*vaddr;		/* kernel virtual address	    */
	uint64_t	paddr;		/* bus (physical) address	    */
	uint32_t	size;		/* bytes			    */
} sof_dma_buf_t;

/*
 * Allocate a DMA ring for the DSP host DMA engines.  The DSP programs 32-bit
 * physical addresses, so the buffer must be contiguous and below 4 GiB.
 *
 * buf     - output, zeroed on failure
 * size    - bytes to allocate
 * return  - 0 on success, -ENOMEM/-EINVAL otherwise
 */
int sof_dma_alloc(sof_dma_buf_t *buf, uint32_t size);

/* Release a ring allocated by sof_dma_alloc(); safe on a zeroed buffer. */
void sof_dma_free(sof_dma_buf_t *buf);

/* Optional explicit cache sync (no-op needed on x86 but kept symmetrical). */
void sof_dma_sync(sof_dma_buf_t *buf, bool to_device);

/* ------------------------------------------------- ES8336 codec bring-up */

/*
 * The ES8336 sits on I2C2 (DesignWare LPSS, PCI 8086:51ea) at address 0x10.
 * sof_es8336_init() maps the controller and verifies the codec ACKs; the
 * actual codec configuration is owned end-to-end by the ported ASoC codec
 * driver.  It is called once from the ported probe chain
 * (port_sof_probe_upper -> port_codec_bringup path).
 *
 * client - the IOService used to (attempt to) open the I2C2 PCI device;
 *          may be shared with VoodooI2C, in which case open() fails and a
 *          shared-access fallback is used.
 * return - 0 when the codec ACKs, negative errno otherwise
 */
int sof_es8336_init(void *client);

/* 1 once sof_es8336_init() succeeded, 0 otherwise. */
int sof_es8336_present(void);

/* One-line human-readable state of the codec bring-up. */
const char *sof_es8336_status(void);

/* Read back the registers that decide whether the analog path is live
 * (diagnostics only; published to the IORegistry). */
void sof_es8336_dump(char *buf, size_t size);

/* Release the I2C2 mapping / PCI ownership taken by sof_es8336_init(). */
void sof_es8336_free(void);

/* ------------------------------------------------------ firmware override */

/*
 * The kext embeds a registry of firmware images (src/fw/sof_fw_registry.c)
 * and serves request_firmware() from it.  "SOF-Firmware" (an IORegistry
 * string property on the audio PCI device - OpenCore DeviceProperties or
 * the personality's own properties) names an embedded image to serve for
 * firmware requests instead of the requested one, making the firmware
 * replaceable without rebuilding the kext.
 *
 * port_fw_set_override() validates the name against the registry and
 * refuses unknown names (-ENOENT) as well as anything that is not a bare
 * file name (-EINVAL); NULL or "" clears the override.  Call it before
 * port_sof_boot() - the value is read during the firmware request inside
 * the boot chain.
 */
int port_fw_set_override(const char *name);

/* active override image name, or NULL when requests resolve by name */
const char *port_fw_override_name(void);

/* bare name of the last firmware image handed out by request_firmware */
const char *port_fw_served_name(void);

/* --------------------------------------------------- ASoC kcontrol bridge */

/*
 * Generic bridge from the IOAudio 0..100 volume model to the ASoC card the
 * ported driver registered.  The control is located by name on the registered
 * card, its [min,max] range is queried through its info() callback and the
 * percent is scaled into that range; every channel of the control receives
 * the same value.
 *
 * This is what makes IOAudio volume changes reach the hardware through
 * upstream code paths only: for playback the target is the firmware volume
 * control "Master Playback Volume" (SOF IPC), for capture "PCM 0 Capture
 * Volume" (DMIC path).  Codec-local controls stay owned by ASoC/DAPM.
 *
 * name    - kcontrol id.name of the target control
 * percent - 0..100
 * return  - 0 on success, -ENODEV when no card is registered,
 *           -ENOENT when the control does not exist, < 0 on callback error
 */
int port_mixer_put_percent(const char *name, unsigned int percent);

/* Read the current value of a control back as 0..100 (for mute save). */
int port_mixer_get_percent(const char *name, unsigned int *percent);

#ifdef __cplusplus
}
#endif

#endif /* __PORT_HOST_H__ */
