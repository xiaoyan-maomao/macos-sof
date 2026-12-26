#ifndef __PORT_LINUX_CLK_PROVIDER_H__
#define __PORT_LINUX_CLK_PROVIDER_H__
/*
 * 最小时钟提供者 shim：只为 da7219（wclk/bclk provider 注册）这类 codec
 * 内部时钟树服务。本移植层没有真实 CCF（公共时钟框架）：
 *   - clk_hw_register() 成功并分配不透明 struct clk 占位，让 codec 的
 *     dai_clks[] 非空、lookup 建立成功；
 *   - 消费侧（clk.h 的 clk_prepare_enable 等）全部是 no-op，不会分发到
 *     ops 回调，时钟树只是"存在"而不"工作"。
 *
 * TODO(未实现)：CCF 核心未移植，determine_rate/set_rate 等 ops 永不被调用。
 * ⚠️ 空指针/野指针风险：clk_hw_register 失败路径返回错误码并由调用方
 * 回滚（上游 codec 已如此）；__clk_get_name 对 NULL clk 返回 NULL。
 * 若未来有驱动真正依赖时钟频率，必须先移植真实 CCF。
 */
#include "kernel.h"
#include "clk.h"

struct clk_hw;
struct clk_rate_request;

#define CLK_SET_RATE_GATE		BIT(0)
#define CLK_SET_PARENT_GATE		BIT(1)
#define CLK_SET_RATE_PARENT		BIT(2)
#define CLK_IGNORE_UNUSED		BIT(3)
#define CLK_IS_CRITICAL			BIT(4)
#define CLK_GET_RATE_NOCACHE		BIT(6)

struct clk_rate_request {
	struct clk_hw *best_parent_hw;
	unsigned long rate;
	unsigned long min_rate;
	unsigned long max_rate;
	unsigned long best_parent_rate;
};

struct clk_ops {
	int (*prepare)(struct clk_hw *hw);
	void (*unprepare)(struct clk_hw *hw);
	int (*is_prepared)(struct clk_hw *hw);
	int (*enable)(struct clk_hw *hw);
	void (*disable)(struct clk_hw *hw);
	int (*is_enabled)(struct clk_hw *hw);
	unsigned long (*recalc_rate)(struct clk_hw *hw, unsigned long parent_rate);
	long (*round_rate)(struct clk_hw *hw, unsigned long rate,
			   unsigned long *parent_rate);
	int (*determine_rate)(struct clk_hw *hw, struct clk_rate_request *req);
	int (*set_rate)(struct clk_hw *hw, unsigned long rate,
			unsigned long parent_rate);
	int (*set_parent)(struct clk_hw *hw, u8 index);
	u8 (*get_parent)(struct clk_hw *hw);
};

struct clk_init_data {
	const char *name;
	const struct clk_ops *ops;
	const char *const *parent_names;
	const struct clk_parent_data *parent_data;
	unsigned int num_parents;
	unsigned long flags;
};

struct clk_hw {
	struct clk *clk;
	const struct clk_init_data *init;
};

struct clk_onecell_data {
	struct clk_hw **hws;
	unsigned int clk_num;
};

/* of 节点在本平台恒为 NULL，provider 路径不会被 ACPI 机器走到 */
static inline int of_clk_add_hw_provider(void *np,
					 struct clk_hw *(*get)(void *, void *),
					 void *data)
{
	(void)np; (void)get; (void)data;
	return -ENODEV;
}

static inline struct clk_hw *of_clk_hw_onecell_get(void *ofccd, void *clk_name)
{
	(void)ofccd; (void)clk_name;
	return NULL;
}

int clk_hw_register(struct device *dev, struct clk_hw *hw);
void clk_hw_unregister(struct clk_hw *hw);

struct clk_lookup;
struct clk_lookup *clkdev_hw_create(struct clk_hw *hw, const char *con_id,
				    const char *dev_fmt, ...);
void clkdev_drop(struct clk_lookup *cl);

#endif
