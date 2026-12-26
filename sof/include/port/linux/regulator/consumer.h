#ifndef __PORT_LINUX_REGULATOR_CONSUMER_H__
#define __PORT_LINUX_REGULATOR_CONSUMER_H__
#include "../kernel.h"
struct regulator;
static inline struct regulator *devm_regulator_get(struct device *d, const char *id) { (void)d; (void)id; return NULL; }
static inline struct regulator *devm_regulator_get_optional(struct device *d, const char *id) { (void)d; (void)id; return NULL; }
static inline struct regulator *regulator_get(struct device *d, const char *id) { (void)d; (void)id; return NULL; }
static inline int regulator_enable(struct regulator *r) { (void)r; return 0; }
static inline int regulator_disable(struct regulator *r) { (void)r; return 0; }
static inline int regulator_disable_deferred(struct regulator *r, int ms) { (void)r; (void)ms; return 0; }
static inline int regulator_allow_bypass(struct regulator *r, bool e) { (void)r; (void)e; return 0; }
static inline void regulator_put(struct regulator *r) { (void)r; }
static inline int devm_regulator_bulk_get_enable(struct device *d, int n,
						 const char * const *names)
{ (void)d; (void)n; (void)names; return 0; }

/* bulk 接口（上游 include/linux/regulator/consumer.h 语义）。
 * 本平台无软件调节器模型：get 成功返回假句柄、enable/disable no-op。 */
struct regulator_bulk_data {
	const char *supply;
	struct regulator *consumer;
};

static inline int devm_regulator_bulk_get(struct device *d, int n,
					  struct regulator_bulk_data *b)
{
	int i;

	if (!d || !b || n <= 0)
		return -EINVAL;
	for (i = 0; i < n; i++)
		b[i].consumer = NULL;	/* 句柄不参与解引用 */
	return 0;
}

static inline int regulator_bulk_get(struct device *d, int n,
				     struct regulator_bulk_data *b)
{
	return devm_regulator_bulk_get(d, n, b);
}

static inline int regulator_bulk_enable(int n, struct regulator_bulk_data *b)
{
	(void)n; (void)b;
	return 0;
}

static inline int regulator_bulk_disable(int n, struct regulator_bulk_data *b)
{
	(void)n; (void)b;
	return 0;
}

static inline int regulator_set_load(struct regulator *r, int load_uA)
{
	(void)r; (void)load_uA;
	return 0;
}

static inline int regulator_get_voltage(struct regulator *r)
{
	(void)r;
	return 0;
}

static inline void regulator_bulk_free(int n, struct regulator_bulk_data *b)
{
	(void)n; (void)b;
}
#endif
