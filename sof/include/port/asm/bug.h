#ifndef __PORT_ASM_BUG_H__
#define __PORT_ASM_BUG_H__
/*
 * 上游 asm/bug.h 的断言宏在 kernel.h 的 WARN_ON/BUG no-op 版本中提供，
 * 这里仅满足 lib/math/int_log.c 等内核库文件的包含链。
 */
#include <linux/kernel.h>
#endif
