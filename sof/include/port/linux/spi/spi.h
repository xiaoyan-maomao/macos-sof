#ifndef __PORT_LINUX_SPI_H__
#define __PORT_LINUX_SPI_H__
/*
 * TODO(未实现)：SPI 子系统空壳 —— rt5651/rt5663/rt5682s 上游仅 include
 * 未使用其中任何 API（各文件中 "spi" 只命中 include 行本身）。
 * 本驱动只走 I2C。
 * ⚠️ 空指针/野指针风险：无（零符号引用）。
 * 若未来引入 SPI codec，需先移植 SPI 控制器模型。
 */
#include <linux/kernel.h>
#endif
