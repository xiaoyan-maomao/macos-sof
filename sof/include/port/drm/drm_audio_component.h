#ifndef _PORT_DRM_AUDIO_COMPONENT_H
#define _PORT_DRM_AUDIO_COMPONENT_H
#include <linux/types.h>
struct drm_audio_component { int dummy; };
struct drm_audio_component_ops { int dummy; };
struct drm_audio_component_audio_ops { int dummy; };
struct drm_audio_component_audio_ops_ring { int dummy; };
#define AUDIO_COMPONENT_GET_ELD 1
#endif
