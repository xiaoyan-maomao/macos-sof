#ifndef __PORT_LINUX_INIT_H__
#define __PORT_LINUX_INIT_H__
#include "kernel.h"
#include "platform_device.h"
#include "i2c.h"
#define __init
#define __initdata
#define __exit
#define __exitdata
#define __devinit
#define __devexit
#define module_init(x)
#define module_exit(x)
#define core_initcall(x)
#define postcore_initcall(x)
#define arch_initcall(x)
#define subsys_initcall(x)
#define fs_initcall(x)
#define device_initcall(x)
#define late_initcall(x)
#define __define_initcall(fn, id)
#define builtin_platform_driver(x)
#define module_platform_driver(x) \
	static int __attribute__((constructor)) port_init_##x(void) { return platform_driver_register(&x); }
#define module_i2c_driver(x) \
	static int __attribute__((constructor)) port_init_##x(void) { return i2c_add_driver(&x); }
#define module_pci_driver(x)
#endif
