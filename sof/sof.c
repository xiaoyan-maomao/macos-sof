/*
 * sof.c - kernel extension entry points.
 *
 * The driver itself is an IOKit service (SOFAudioDevice, matched through the
 * IOKitPersonalities in Info.plist).  These two functions only run when the
 * kext is loaded or unloaded and are used to leave a trace in the kernel log.
 */

#include <mach/mach_types.h>
#include <IOKit/IOLib.h>

#define SOF_DRIVER_BANNER \
	"SOF: Intel SST audio driver 1.0.0 (cAVS 2.5, ADL-P firmware)"

kern_return_t sof_start(kmod_info_t *ki, void *d);
kern_return_t sof_stop(kmod_info_t *ki, void *d);

kern_return_t sof_start(kmod_info_t *ki, void *d)
{
	(void)ki;
	(void)d;

	IOLog(SOF_DRIVER_BANNER "\n");

	return KERN_SUCCESS;
}

kern_return_t sof_stop(kmod_info_t *ki, void *d)
{
	(void)ki;
	(void)d;

	IOLog("SOF: Intel SST audio driver unloaded\n");

	return KERN_SUCCESS;
}
