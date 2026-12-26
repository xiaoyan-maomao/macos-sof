#ifndef __PORT_LINUX_PINCTRL_CONSUMER_H__
#define __PORT_LINUX_PINCTRL_CONSUMER_H__
#include "../kernel.h"
struct pinctrl;
struct pinctrl_state;
static inline struct pinctrl *devm_pinctrl_get(struct device *d) { (void)d; return NULL; }
static inline struct pinctrl_state *pinctrl_lookup_state(struct pinctrl *p, const char *n) { (void)p; (void)n; return NULL; }
static inline int pinctrl_select_state(struct pinctrl *p, struct pinctrl_state *s) { (void)p; (void)s; return 0; }
static inline int pinctrl_pm_select_default_state(struct device *d) { (void)d; return 0; }
static inline int pinctrl_pm_select_sleep_state(struct device *d) { (void)d; return 0; }
static inline int pinctrl_pm_select_idle_state(struct device *d) { (void)d; return 0; }
#endif
