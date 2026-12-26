#ifndef __PORT_LINUX_ACPI_H__
#define __PORT_LINUX_ACPI_H__
#include "kernel.h"
#include "device.h"

#define AE_OK			0
#define AE_ERROR		1
#define AE_CTRL_TERMINATE	0x100
#define ACPI_FAILURE(st)	((st) != AE_OK)
#define ACPI_ID_LEN		9
#define ACPI_MATCH_HID_LEN	16
#define ACPI_ALLOCATE_BUFFER	((size_t)-1)
#define ACPI_TYPE_PACKAGE	4
#define ACPI_STA_DEVICE_PRESENT	0x1

/* 本驱动用到的固件表签名（上游 include/acpi/actbl*.h） */
#define ACPI_SIG_NHLT		"NHLT"

/*
 * 上游 struct acpi_table_header（include/acpi/actbl.h），36 字节定长头。
 * intel-nhlt.c 只用它取表长和判断表存在。
 * acpi_get_table()/acpi_put_table() 的声明放在本文件末尾
 * （依赖下方 typedef acpi_status）。
 */
struct acpi_table_header {
	char signature[4];
	u32 length;
	u8 revision;
	u8 checksum;
	char oem_id[6];
	char oem_table_id[8];
	u32 oem_revision;
	char asl_compiler_id[4];
	u32 asl_compiler_revision;
} __packed;

/*
 * 本机用 ACPI 固件表，编解码器驱动里的 CONFIG_ACPI 分支（匹配表）必须编译。
 * 只在本头文件里打开，避免影响到不使用 ACPI 的移植文件。
 */
#ifndef CONFIG_ACPI
#define CONFIG_ACPI 1
#endif

typedef void *acpi_handle;
typedef int acpi_status;
typedef u32 acpi_object_type;

struct acpi_device_status {
	u32 present:1;
	u32 enabled:1;
	u32 show_in_ui:1;
	u32 functional:1;
	u32 battery_present:1;
};

struct acpi_device {
	void *handle;
	struct acpi_device_status status;
	const char *pnp;
	struct device dev;
};

typedef struct acpi_buffer { size_t length; void *pointer; } acpi_buffer;

union acpi_object {
	acpi_object_type type;
	struct { u32 count; union acpi_object *elements; } package;
};

/*
 * Upstream shape (include/linux/acpi.h).  The previous port-side version
 * dropped active_low, so the machine driver's { 0, 0, true } initialiser
 * was silently meaning something else; sof_es8336.c relies on the upstream
 * layout: speakers-enable is crs_entry_index 0 with active_low = true.
 */
struct acpi_gpio_params {
	int crs_entry_index;
	int line_index;
	bool active_low;
};

struct acpi_gpio_mapping {
	const char *name;
	const struct acpi_gpio_params *data;
	unsigned int size;
	unsigned int quirks;
};

#define ACPI_GPIO_QUIRK_ONLY_GPIOIO	(1 << 3)
#define ACPI_COMPANION(d)		((struct acpi_device *)NULL)
#define acpi_evaluate_dsm(a, b, c, d, e)	((void *)NULL)

/* 上游 suspend 路径用它选择 D 状态；本机不做 ACPI 电源状态迁移 */
enum {
	ACPI_STATE_S0 = 0,
	ACPI_STATE_S1,
	ACPI_STATE_S2,
	ACPI_STATE_S3,
	ACPI_STATE_S4,
	ACPI_STATE_S5,
};
static inline int acpi_target_system_state(void) { return ACPI_STATE_S0; }

int acpi_dev_present(const char *hid, const char *uid, int hr);
struct acpi_device *acpi_fetch_acpi_dev(acpi_handle h);
const char *acpi_dev_name(struct acpi_device *adev);
struct acpi_device *acpi_dev_get_first_match_dev(const char *hid, const char *uid, int i);
int acpi_dev_add_driver_gpios(struct acpi_device *adev, const struct acpi_gpio_mapping *map);
void acpi_dev_put(struct acpi_device *adev);
acpi_status acpi_evaluate_object_typed(acpi_handle h, const char *n, void *a,
				       struct acpi_buffer *b, acpi_object_type t);
acpi_status acpi_get_devices(const char *hid,
			     acpi_status (*fn)(acpi_handle, u32, void *, void **),
			     void *ctx, void **ret);
acpi_status acpi_extract_package(union acpi_object *o, void *fmt, void *state);
/* 由 port_asoc_stubs.c 实现：返回手工 probe 的编解码器物理设备 */
struct device *acpi_get_first_physical_node(struct acpi_device *a);
#define ACPI_PTR(x)	(x)

/*
 * 上游 acpi_get_table()/acpi_put_table()（drivers/acpi/tables.c）的移植接口。
 * 由 port_acpi_tables.cpp 用 IOKit 实现：
 *   - 成功时返回"完整表的一份私有拷贝"（或 ACPICA 的持久表缓存），
 *     调用方遍历表内容时不需要额外映射；
 *   - 用完必须 acpi_put_table()，两者配对（与上游语义一致）。
 */
acpi_status acpi_get_table(const char *signature, u32 instance,
			   struct acpi_table_header **out_table);
void acpi_put_table(struct acpi_table_header *table);

#endif
