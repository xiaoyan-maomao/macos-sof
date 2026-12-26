#ifndef __PORT_LINUX_LEDS_H__
#define __PORT_LINUX_LEDS_H__
#include "kernel.h"
struct led_classdev { const char *name; void (*brightness_set)(struct led_classdev *l, int b); };
#endif
