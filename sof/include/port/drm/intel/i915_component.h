#ifndef __PORT_I915_COMPONENT_H__
#define __PORT_I915_COMPONENT_H__
#include <linux/kernel.h>
#include <linux/device.h>
#define I915_AUDIO_COMPONENT_NAME_LEN 16
struct i915_audio_component { struct { struct device *dev; } *dev; void *audio_ops; void *ops; int irq; };
struct i915_audio_component_audio_ops { void *audio_ptr; void (*pin_eld_notify)(void *audio_ptr, int port, int pipe); int (*get_power)(void *audio_ptr); void (*put_power)(void *audio_ptr); };
struct i915_audio_component_ops { struct { int dummy; } *owner; int (*get_power)(void *, int); void (*put_power)(void *, int); int (*get_cdclk_freq)(void *); int (*sync_audio_rate)(void *, int, int, int); };
#define i915_component_master_match(a, b) 0
#endif
