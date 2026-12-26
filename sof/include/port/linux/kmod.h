/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * linux/kmod.h shim：request_module 等已在 kernel.h；module_put 由
 * linux/module.h 统一提供——本文件不再重复定义（同一 TU 同时 include
 * kmod.h 和 module.h 会构成 function redefinition）。
 */
#ifndef _PORT_KMOD_H_H
#define _PORT_KMOD_H_H
#include <linux/types.h>
#endif
