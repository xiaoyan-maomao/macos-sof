#ifndef __PORT_SDW_INTEL_H__
#define __PORT_SDW_INTEL_H__
#include "sdw.h"
struct sdw_intel_acpi_info { u32 link_mask; u32 shim_mask; u32 alh_mask; u32 clock_stop_mode; };
struct sdw_intel_ctx { int dummy; };
struct sdw_intel_ops { int dummy; };
struct sdw_intel_slave_id { int dummy; };
struct sdw_intel_res { int dummy; };
static inline int sdw_intel_acpi_scan(void *adev, struct sdw_intel_acpi_info *info)
{ (void)adev; if (info) info->link_mask = 0; return 0; }
static inline struct sdw_intel_ctx *sdw_intel_probe(void *res) { (void)res; return NULL; }
static inline int sdw_intel_exit(void *ctx) { (void)ctx; return 0; }
static inline void sdw_intel_enable_irq(void *res, bool e) { (void)res; (void)e; }
static inline int sdw_intel_startup(void *ctx) { (void)ctx; return 0; }
#define SDW_SHIM_BASE			0x2C000
#define SDW_ALH_BASE			0x2C800
#endif
