/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * port_asoc_stubs.c - boundary between the ported SOF core and macOS.
 * Signatures follow sof-priv.h / hda.h / sof-audio.h exactly.  ASoC has no
 * counterpart in the macOS kernel: PCM/DAPM work is owned by IOAudioEngine,
 * so these entry points report "no stream" or return success.
 */

#include <linux/kernel.h>
#include <linux/pci.h>
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/memalloc.h>
#include <sound/soc.h>
#include <sound/hdaudio_ext.h>
#include <sound/soc-acpi-intel-match.h>
#include <sound/soc-acpi-intel-ssp-common.h>
#include <linux/acpi.h>
#include <linux/platform_device.h>
#include <linux/device/faux.h>
#include <linux/i2c.h>
/* ES8336 功放/MCLK 粘合：gpiod_* 与 port_gpio_* 的声明 */
#include <linux/gpio/consumer.h>

extern struct snd_soc_acpi_mach snd_soc_acpi_intel_adl_machines[];

/* port_compat.cpp 提供的毫秒时钟（IPC 探测的忙等用）；本文件是 C，
 * 符号在 port_compat.cpp 以 extern "C" 定义，C 侧直接声明即可 */
extern unsigned long port_jiffies(void);

/*
 * macOS 没有 Linux 的 driver core。上游 ASoC 假定总线已经把 driver 绑到
 * struct device 上：fmt_single_name() 会直接读 dev->driver->name。这里的
 * 伪 PCI 设备是手工清零构造的，必须补上这条绑定，否则解引用 NULL 会 panic。
 */
static struct device_driver port_sof_pci_driver = {
	.name = "sof-audio-pci-intel-tgl",
};


#include "../../alsa/sof-priv.h"
#include "../../alsa/ops.h"
#include "../../alsa/intel/hda.h"

extern struct snd_sof_dsp_ops sof_tgl_ops;
extern struct snd_soc_acpi_mach *hda_machine_select(struct snd_sof_dev *sdev);
extern void hda_set_mach_params(struct snd_soc_acpi_mach *mach,
				struct snd_sof_dev *sdev);
extern const struct sof_intel_dsp_desc tgl_chip_info;

/* hda_dsp_trace_init/release/trigger 已由 6.14 原版 alsa/intel/hda-trace.c 提供，此处删除旧桩。 */
int snd_sof_debugfs_buf_item(struct snd_sof_dev *sdev, void *base, size_t size,
			     const char *name, mode_t mode)
{ (void)sdev; (void)base; (void)size; (void)name; (void)mode; return 0; }
int snd_sof_debugfs_add_region_item_iomem(struct snd_sof_dev *sdev,
		enum snd_sof_fw_blk_type blk_type, u32 offset, size_t size,
		const char *name, enum sof_debugfs_access_type access_type)
{ (void)sdev; (void)blk_type; (void)offset; (void)size; (void)name; (void)access_type; return 0; }
int snd_sof_dbg_memory_info_init(struct snd_sof_dev *sdev)
{ (void)sdev; return 0; }
void snd_sof_dsp_dbg_dump(struct snd_sof_dev *sdev, const char *msg, u32 flags)
{ (void)sdev; (void)msg; (void)flags; }
void snd_sof_handle_fw_exception(struct snd_sof_dev *sdev, const char *msg)
{ (void)sdev; (void)msg; }

/* ---- SOF core helpers ---- */
/*
 * sof_io_write/write64、sof_mailbox_read/write、sof_block_read/write 已由
 * 6.14 原版 alsa/iomem-utils.c 提供（其中 sof_block_* 用的正是
 * snd_sof_dsp_get_bar_index() 做 SOF_FW_BLK_TYPE_* → BAR 索引转换，
 * 即当年修掉的"直索引 bar[] 读到 DRSM 窗口"问题），旧桩整体删除。
 */

/*
 * debugfs is not available in the macOS kernel; the debug region files are
 * only read from Linux debugfs, so their registration is skipped.
 *
 * ⚠️ 但上游此处还负责 INIT_LIST_HEAD(&sdev->dfsentry_list)（debug.c:360）。
 * 2026-12-20 实测：ipc3-dtrace.c 进入编译后，debugfs_create_trace_filter()
 * 会对该链表 list_add——空桩跳过初始化时链表头是栈上垃圾，
 * list_add 写野指针直接 panic（启动初期，FW_READY 后 trace init 时）。
 * 这里保留"不建 debugfs 文件"的跳过语义，但链表头必须初始化。
 */
int snd_sof_dbg_init(struct snd_sof_dev *sdev)
{
	if (!sdev)
		return -EINVAL;
	INIT_LIST_HEAD(&sdev->dfsentry_list);
	return 0;
}
void snd_sof_free_debug(struct snd_sof_dev *sdev)
{
	(void)sdev;
}

/* snd_ctl_notify_one / snd_ctl_notify 等 ALSA 控制核心已由 6.14 原版
 * core/control.c 提供，旧桩删除。 */
/* the card the ported ASoC core registered; the IOAudio mixer bridge below
 * resolves IOAudio volume requests against it.  Written only from the
 * register/free paths of the card itself. */
static struct snd_card *g_port_card;

int port_snd_card_create(struct device *parent, int idx, const char *id,
			 void *module, size_t extra, struct snd_card **card_ret)
{
	struct snd_card *card = (struct snd_card *)port_kzalloc(sizeof(*card), 0);

	(void)module;
	(void)extra;
	if (!card)
		return -ENOMEM;
	card->number = idx;
	card->dev = parent;
	INIT_LIST_HEAD(&card->controls);
	if (id)
		strscpy(card->id, id, sizeof(card->id));
	if (card_ret)
		*card_ret = card;
	return 0;
}
int port_snd_card_free(struct snd_card *card)
{
	if (g_port_card == card)
		g_port_card = NULL;
	port_kfree(card);
	return 0;
}
static struct snd_kcontrol *port_ctl_find_by_name(struct snd_card *card,
						  const char *name)
{
	struct snd_kcontrol *k;

	if (!card)
		return NULL;
	list_for_each_entry(k, &card->controls, list) {
		if (strcmp(k->id.name, name) == 0)
			return k;
	}
	return NULL;
}
void port_ucm_apply_defaults(struct snd_card *card);

int port_snd_card_register(struct snd_card *card)
{
	/*
	 * Upstream: snd_card_register() is the last step of card
	 * instantiation, when all controls exist.  On Linux the userland
	 * UCM starts applying its EnableSequence right after this; do the
	 * same here (see port_ucm_apply_defaults()).
	 */
	g_port_card = card;
	port_ucm_apply_defaults(card);
	return 0;
}

/*
 * port_ucm_apply_defaults - the userspace-free equivalent of the
 * alsa-ucm-conf EnableSequence for the ES8316 playback path.
 *
 * On Linux these settings are applied by UCM/alsactl from userspace as
 * soon as the card appears.  There is no such userland on macOS, so the
 * same controls are applied here through their normal put() callbacks --
 * which for DAPM mixer switches updates the kcontrol value cache, marks
 * the paths connected and re-runs dapm_power_widgets, exactly like
 * `amixer cset` would.
 *
 * Why this matters: after ES8316_RESET=0x3f every mixer switch in the
 * codec is 0 = disconnected.  With no input connected, DAPM keeps
 * "Left/Right Headphone Mixer" and everything downstream (charge pump,
 * headphone driver) powered down and the DAC data never reaches the
 * output pins - the speakers stay silent even though I2S data flows.
 *
 * Controls applied (all from upstream es8316.c):
 *   "Left Headphone Mixer Left DAC Switch"   -> 1  (route L DAC into HP mixer)
 *   "Right Headphone Mixer Right DAC Switch" -> 1  (route R DAC into HP mixer)
 *   "Headphone Mixer Volume"                 -> 11 (mixer gain -4.5dB; reset
 *                                                    default 0 is -12dB)
 */
int port_mixer_put_percent(const char *name, unsigned int percent);
int port_mixer_get_percent(const char *name, unsigned int *percent);
void port_ucm_apply_defaults(struct snd_card *card)
{
	/*
	 * Linux 上由 alsactl/UCM 在播放前推好的 codec 控件（macOS 无用户态）。
	 * TLV 语义（DB_SCALE(-9600,50,mute)）：raw 0 = -96dB（mute）、raw 0xc0
	 * = 0dB 满音量 —— 复位默认 0xc0 就是满音量，**音量层不是无声原因**
	 * （2026-12-20 17:2x 曾把 invert 语义读反推了 0/0=-96dB，幸好
	 * update_bits new==old 未写硬件，此处改回正确值并留档教训：
	 * TLVD_DB_SCALE(min_dB, step, mute) 的 raw→dB = min + step*raw）。
	 * 双通道控件 put 期望 value[0]/[1]（SOC_DOUBLE），单通道忽略 [1]。
	 */
	static const struct {
		const char *name;
		long value[2];		/* [0]=ch0, [1]=ch1；单通道控件忽略 [1] */
	} defaults[] = {
		{ "Left Headphone Mixer Left DAC Switch",   { 1,   0 } },
		{ "Right Headphone Mixer Right DAC Switch", { 1,   0 } },
		{ "Headphone Mixer Volume",                 { 11, 11 } },
		{ "DAC Playback Volume",                    { 0xc0, 0xc0 } },
		{ "ADC Capture Volume",                     { 0xc0, 0xc0 } },
		/*
		 * Linux 播放前 alsactl/UCM 还会 unmute 这些路由开关
		 * （我们自己的 Ubuntu 采集脚本就写了
		 *   "amixer sset Speaker 100% unmute"）—— Speaker/Headphone
		 * Switch 是 tplg/DAPM 路由开关，默认 off 时 fw 管线照跑、
		 * DMA 照走、codec 寄存器全对，但数据到不了输出 —— 与全部
		 * 现象吻合（无声+音爆+零错误日志）。LOUT/ROUT(HP 输出)接
		 * 本机功放，Headphone Switch 同样必须开。
		 */
		{ "Speaker Switch",                         { 1,   1 } },
		{ "Headphone Switch",                       { 1,   1 } },
		/*
		 * 采集走板载 DMIC（PCM1C→DMIC0，PCM2C→DMIC1 兜底）：
		 * Dmic0/1 的 Switch/Volume 默认 off/复位值 → 固件 DMIC 管线
		 * 静音 → cring 全零 → macOS 输入电平表不动（2026-12-20 实测）。
		 * Linux 上由 alsactl restore 推。
		 */
		{ "Dmic0 Capture Switch",                   { 1,   1 } },
		{ "Dmic0 Capture Volume",                   { 0xc0, 0xc0 } },
		{ "Dmic1 2nd Capture Volume",               { 0xc0, 0xc0 } },
		/*
		 * alsa-ucm-conf BootSequence（sof-essx8336 官方）的剩余步骤：
		 *   DAC Source Mux=0（LDATA→LDAC, RDATA→RDAC）—— DAC 输入源
		 *   选择，缺省错源时播放数据进不了 DAC（"不不不"最强候选）；
		 *   Headphone Playback Volume=3/3（CPHP_ICAL_VOL，HP 驱动增益
		 *   0dB；复位默认 0=-48dB）；Digital Mic Mux=0（采集侧）。
		 */
		{ "DAC Source Mux",                         { 0,   0 } },
		{ "Headphone Playback Volume",              { 3,   3 } },
		{ "Digital Mic Mux",                        { 0,   0 } },
	};
	unsigned int i;
	struct snd_kcontrol *k;
	int listed = 0;

	if (!card)
		return;

	/*
	 * 控件名普查：把 card 上全部 kcontrol 名字打出来（一次），避免
	 * 拓扑 kcontrol 命名（前缀/顺序）与预期不符时盲猜。
	 */
	list_for_each_entry(k, &card->controls, list) {
		if (k->id.name) {
			port_log("ucm: ctl[%d] '%s'\n", listed, k->id.name);
			listed++;
		}
	}
	port_log("ucm: %d controls total\n", listed);

	for (i = 0; i < ARRAY_SIZE(defaults); i++) {
		struct snd_ctl_elem_value ucontrol;
		struct snd_ctl_elem_info uinfo;
		unsigned int ch, count = 2;

		k = port_ctl_find_by_name(card, defaults[i].name);
		if (!k || !k->put) {
			port_log("ucm: control '%s' not found\n",
				 defaults[i].name);
			continue;
		}

		/*
		 * 控件实际通道数由 info 回调给出（Dmic0 Capture Volume /
		 * Switch 是 4 声道控件，PGA1.0 等是 2 声道，codec 控件可能
		 * 1 声道）。此前固定只写 [0]/[1] 并 memset 清零，4 声道
		 * Dmic0 的 ch2/ch3 被写成 volume=0/switch=0 —— 固件日志
		 * 实证（volume_ctrl_set_cmd channel=2/3 value=0）：
		 * DMIC 管线一半通道被我们自己的默认值静音。
		 * ⚠️ 空指针风险：k->info 判空后再调；uinfo 清零。
		 */
		memset(&uinfo, 0, sizeof(uinfo));
		if (k->info && k->info(k, &uinfo) == 0 && uinfo.count > 0)
			count = uinfo.count;
		if (count > ARRAY_SIZE(ucontrol.value.integer.value))
			count = ARRAY_SIZE(ucontrol.value.integer.value);

		memset(&ucontrol, 0, sizeof(ucontrol));
		for (ch = 0; ch < count; ch++)
			ucontrol.value.integer.value[ch] =
				defaults[i].value[(ch < 2) ? ch : 0];
		k->put(k, &ucontrol);
		port_log("ucm: put '%s' %ld/%ld (%u ch)\n", defaults[i].name,
			 defaults[i].value[0], defaults[i].value[1], count);
	}

	/*
	 * 固件侧 PGA 音量（"1 Master Playback Volume" = pipeline 上的 PGA1.0，
	 * alsatplg 给重复控件名加了 pipeline 序号前缀，裸名不存在）：
	 * Linux 上由 alsactl restore/UCM 在启动后补设；运行快照实测其值为
	 * 0%（pipeline 主增益静音）—— codec 全链正常也无声。此处按 UCM
	 * 语义推到 100%，走上游 IPC 增益路径。
	 */
	{
		int ret = port_mixer_put_percent("PGA1.0 1 Master Playback Volume", 100);

		port_log("ucm: PGA1.0 1 Master Playback Volume -> 100%% ret=%d\n", ret);
	}

	/*
	 * 采集主链增益：本机采集走 PCM1C → EQIIR → Dmic0（PGA 控件名为
	 * "Dmic0 Capture Volume"，4 声道，TLV -50..+30dB）。
	 * "PGA2.0 2 PCM 0 Capture Volume" 是 PCM0C（SSP0.IN/ES8336）管线
	 * 的控件，对 DMIC 采集路径没有任何作用；同时保留给 SS 模拟输入。
	 */
	{
		int ret = port_mixer_put_percent("Dmic0 Capture Volume", 100);
		int ret2 = port_mixer_put_percent("PGA2.0 2 PCM 0 Capture Volume", 100);

		port_log("ucm: Dmic0 Capture Volume -> 100%% ret=%d (PGA2.0 ret=%d)\n",
			 ret, ret2);
	}

	/*
	 * MCLK 引脚诊断（下段无声关键验证，移到此处保证必跑——pop-work
	 * 依赖 DAPM Speaker Power 事件，不上电时不触发）：
	 * I2S_MCLK1_OUT = GPP_D_19（全局 pin 118 → 社区内 pad 51）。
	 * PMODE(bit13:10) != 0 → native function，MCLK 可出引脚；
	 * PMODE == 0 → GPIO 模式，MCLK 不出 → codec 无时钟（配置全对但输出静音）。
	 * 2026-12-13 原样移植：诊断暂停（上游不做此操作）。
	 */
	/* {
		extern unsigned int port_gpio_dump_padcfg(unsigned int padno);

		port_log("ucm: MCLK pin GPP_D_19 padcfg0=0x%08x (pmode=bit13:10)\n",
			 port_gpio_dump_padcfg(51));
	} */
}
int port_snd_device_new(struct snd_card *card, int type, void *device_data,
			void *ops, struct snd_device **dev_ret)
{
	(void)card; (void)type; (void)device_data; (void)ops;
	if (dev_ret)
		*dev_ret = NULL;
	return 0;
}
/* snd_pcm_new / snd_pcm_new_internal 已由 6.14 原版 core/pcm.c 提供，旧桩删除。 */

/* ---- IOAudio 0..100 <-> ASoC kcontrol bridge ---- */
/*
 * The IOAudio engine models volume as 0..100 per channel; the ASoC card the
 * ported driver registered models it as named kcontrols with driver-defined
 * ranges.  This bridge resolves a control by name, queries its range through
 * its own info() callback (no hardcoded scale) and applies one value to every
 * channel of the control through its own put() callback.
 *
 * The host glue (sof_audio.cpp) targets the firmware gain controls that the
 * topology provides ("Master Playback Volume" for playback, "PCM 0 Capture
 * Volume" for the DMIC capture path) so the level change travels through the
 * upstream SOF IPC path.  No codec register is ever written from here.
 */
int port_mixer_put_percent(const char *name, unsigned int percent)
{
	struct snd_card *card = g_port_card;
	struct snd_kcontrol *k;
	struct snd_ctl_elem_info uinfo;
	struct snd_ctl_elem_value ucontrol;
	unsigned int channels, i;
	long min, max, value;
	int ret;

	if (!card)
		return -ENODEV;
	if (!name)
		return -EINVAL;

	k = port_ctl_find_by_name(card, name);
	if (!k || !k->info || !k->put)
		return -ENOENT;

	memset(&uinfo, 0, sizeof(uinfo));
	ret = k->info(k, &uinfo);
	if (ret < 0)
		return ret;

	min = uinfo.value.integer.min;
	max = uinfo.value.integer.max;
	/* a degenerate range cannot represent a level: refuse instead of
	 * silently writing a wrong value */
	if (max <= min)
		return -EIO;

	if (percent > 100)
		percent = 100;
	value = min + (long)(((long long)(max - min) * percent) / 100);

	channels = uinfo.count ? uinfo.count : 1;
	/*
	 * 不能用 k->count 钳通道数：ALSA kcontrol 的 k->count 是"同一元素
	 * 的份数"（SOF 控件创建时为 1），真实通道数由 info 回调给出
	 * （PGA1.0=2、Dmic0=4）。此前 `if (channels > k->count) channels =
	 * k->count` 把每次百分比 put 钳成 1 声道，再 memset 清零其余通道：
	 *   - 固件实证：PGA1.0 播放音量 put 发出 channel0=65536, channel1=0
	 *     → 右声道被静音 → 双扬声器只有左声道出声，右声道只剩功放上电
	 *     一声"音爆"；
	 *   - Dmic0 Capture Volume 发出 ch0=655434, ch1/2/3=0 → 采集只剩
	 *     通道 0 有信号（探针 ich0 100%、ich1..3 0%）。
	 * 只按 ucontrol 数组容量钳制，保证绝不越界。
	 */
	if (channels > ARRAY_SIZE(ucontrol.value.integer.value))
		channels = ARRAY_SIZE(ucontrol.value.integer.value);

	memset(&ucontrol, 0, sizeof(ucontrol));
	for (i = 0; i < channels; i++)
		ucontrol.value.integer.value[i] = value;

	ret = k->put(k, &ucontrol);
	if (ret < 0)
		return ret;

	port_log("mixer: %s -> %u%% (value %ld, range %ld..%ld, %u ch)\n",
		 name, percent, value, min, max, channels);
	return 0;
}

int port_mixer_get_percent(const char *name, unsigned int *percent)
{
	struct snd_card *card = g_port_card;
	struct snd_kcontrol *k;
	struct snd_ctl_elem_info uinfo;
	struct snd_ctl_elem_value ucontrol;
	long min, max, value;
	int ret;

	if (!percent)
		return -EINVAL;
	*percent = 0;
	if (!card)
		return -ENODEV;
	if (!name)
		return -EINVAL;

	k = port_ctl_find_by_name(card, name);
	if (!k || !k->info || !k->get)
		return -ENOENT;

	memset(&uinfo, 0, sizeof(uinfo));
	ret = k->info(k, &uinfo);
	if (ret < 0)
		return ret;

	memset(&ucontrol, 0, sizeof(ucontrol));
	ret = k->get(k, &ucontrol);
	if (ret < 0)
		return ret;

	min = uinfo.value.integer.min;
	max = uinfo.value.integer.max;
	value = ucontrol.value.integer.value[0];

	if (max > min) {
		long long scaled = ((long long)(value - min) * 100) / (max - min);

		if (scaled < 0)
			scaled = 0;
		if (scaled > 100)
			scaled = 100;
		*percent = (unsigned int)scaled;
	}
	return 0;
}
/* snd_ctl_enum_info / snd_ctl_find_id / snd_ctl_notify 已由 6.14 原版
 * core/control.c 提供，旧桩删除。 */


/* ================= macOS ACPI emulation (single ES8336 device) ========= */
static struct acpi_device fake_es8336;

static bool fake_acpi_match(const char *hid)
{
	if (!hid)
		return false;
	return !strcmp(hid, "ESSX8336") || !strcmp(hid, "ESSX8326") ||
	       !strcmp(hid, "ESSX8316");
}

int acpi_dev_present(const char *hid, const char *uid, int hr)
{
	(void)uid;
	(void)hr;
	return fake_acpi_match(hid);
}

struct acpi_device *acpi_fetch_acpi_dev(acpi_handle h)
{
	return (h == (acpi_handle)&fake_es8336) ? &fake_es8336 : NULL;
}

const char *acpi_dev_name(struct acpi_device *adev)
{
	(void)adev;
	return "ESSX8336:00";
}

struct acpi_device *acpi_dev_get_first_match_dev(const char *hid, const char *uid, int i)
{
	(void)uid;
	(void)i;
	return fake_acpi_match(hid) ? &fake_es8336 : NULL;
}

/* acpi_dev_add_driver_gpios() lives in port_gpiolib.c together with the
 * gpiod_* implementation it feeds */

void acpi_dev_put(struct acpi_device *adev)
{
	(void)adev;
}

acpi_status acpi_evaluate_object_typed(acpi_handle h, const char *n, void *a,
				       struct acpi_buffer *b, acpi_object_type t)
{
	(void)h; (void)n; (void)a; (void)b; (void)t;
	return AE_ERROR;
}

acpi_status acpi_get_devices(const char *hid,
			     acpi_status (*fn)(acpi_handle, u32, void *, void **),
			     void *ctx, void **ret)
{
	if (!fake_acpi_match(hid))
		return AE_OK;
	return fn((acpi_handle)&fake_es8336, 0, ctx, ret);
}

acpi_status acpi_extract_package(union acpi_object *o, void *fmt, void *state)
{
	(void)o; (void)fmt; (void)state;
	return AE_ERROR;
}

/* ================= macOS platform driver model ========= */
static struct platform_driver *port_platform_drivers[16];
/*
 * 已注册但还没匹配到 driver 的 platform device 等 driver 后到再 probe。
 * Linux driver core 的匹配是双向的：device/driver 谁先注册都行，后到者
 * 触发 probe。port 的 shim 原来只有"device 注册时单向找 driver"——
 * snd_soc_util_init() 先 platform_device_register_simple("snd-soc-dummy")
 * 后 platform_driver_register(&soc_dummy_driver)，device 注册时 driver 还
 * 没注册，probe 从没跑过 → snd-soc-dummy component 从未注册 → tplg 加载
 * link "DMIC" 时 "Component snd-soc-dummy not found for link DMIC" →
 * -EPROBE_DEFER(-517) → 拓扑加载失败。
 */
static struct platform_device *port_platform_devices[32];

static void port_platform_try_probe(struct platform_device *pdev,
				    struct platform_driver *drv)
{
	if (!pdev || !drv || !drv->driver.name || !pdev->name)
		return;
	if (pdev->dev.driver)
		return;	/* 已绑定过，不重复 probe */
	if (strcmp(drv->driver.name, pdev->name))
		return;
	/* Linux 在 probe 前由 driver core 完成绑定 */
	pdev->dev.driver = &drv->driver;
	port_log("upper: machine probe %s begin", pdev->name);
	if (drv->probe)
		drv->probe(pdev);
	port_log("upper: machine probe %s end", pdev->name);
}

int platform_driver_register(struct platform_driver *drv)
{
	int i, j;

	for (i = 0; i < 16; i++) {
		if (!port_platform_drivers[i]) {
			port_platform_drivers[i] = drv;
			/* 回扫已注册 device：driver 后到时补做匹配 probe */
			for (j = 0; j < 32; j++)
				if (port_platform_devices[j])
					port_platform_try_probe(
						port_platform_devices[j], drv);
			return 0;
		}
	}
	return -ENOMEM;
}
void platform_driver_unregister(struct platform_driver *drv)
{
	int i;

	for (i = 0; i < 16; i++)
		if (port_platform_drivers[i] == drv)
			port_platform_drivers[i] = NULL;
}
static void port_add_hdmi_cpu_dais(struct snd_sof_dev *sdev);
static void port_machine_pre_probe(struct device *parent);

struct platform_device *platform_device_register_data(struct device *parent,
	const char *name, int id, const void *data, size_t size)
{
	struct platform_device *pdev;
	int i;

	pdev = (struct platform_device *)port_kzalloc(sizeof(*pdev), 0);
	if (!pdev)
		return NULL;
	pdev->name = name;
	pdev->id = id;
	pdev->dev.init_name = name;
	pdev->dev.parent = parent;
	if (data && size) {
		pdev->dev.platform_data = port_kmalloc(size, 0);
		if (!pdev->dev.platform_data) {
			port_kfree(pdev);
			return NULL;
		}
		memcpy(pdev->dev.platform_data, data, size);
	}

	/* SOF machine 设备注册时（见 port_machine_pre_probe 注释）补 iDisp DAI */
	if (parent)
		port_machine_pre_probe(parent);

	for (i = 0; i < 16; i++) {
		struct platform_driver *drv = port_platform_drivers[i];

		if (drv && drv->driver.name && !strcmp(drv->driver.name, name)) {
			port_platform_try_probe(pdev, drv);
			return pdev;
		}
	}

	/*
	 * 没有匹配的 platform driver：若它稍后才注册（snd_soc_util_init
	 * 就是 device 先、driver 后），由 platform_driver_register 回扫
	 * 这里登记的 device 补做 probe。不存则永不 probe。
	 */
	for (i = 0; i < 32; i++) {
		if (!port_platform_devices[i]) {
			port_platform_devices[i] = pdev;
			break;
		}
	}
	port_log("upper: no platform drv for %s (deferred)", name);
	return pdev;
}

/* ================= 编解码器 / HDMI / DMIC 组件接入 ================= */

static struct i2c_client port_es8336_client;
static int port_codec_ready;

/* sof_iokit.cpp 里的 I2C2 + ES8336 初始化（幂等） */
extern int sof_es8336_init(void *client);
/* port_compat.cpp 里保存的驱动对象，I2C2 的 open() 需要它 */
extern void *port_get_owner(void);

/*
 * 手工完成 Linux i2c driver core 的 probe：本机没有 i2c bus 驱动模型，
 * machine driver 的 sof_es8336_probe 通过 acpi_get_first_physical_node()
 * 找编解码器物理设备，这里提供唯一的 ES8336 client。
 */
int port_codec_bringup(void)
{
	struct i2c_driver *drv = port_i2c_driver();
	int ret;

	if (port_codec_ready)
		return 0;

	if (!drv || !drv->probe) {
		port_log("codec: bringup %d", -ENODEV);
		return -ENODEV;
	}

	memset(&port_es8336_client, 0, sizeof(port_es8336_client));
	port_es8336_client.addr = 0x10;
	port_es8336_client.irq = 0;
	port_es8336_client.dev.init_name = "i2c-ESSX8336:00";
	port_es8336_client.dev.driver = &drv->driver;

	ret = drv->probe(&port_es8336_client);
	if (ret < 0) {
		port_log("codec: bringup %d", ret);
		return ret;
	}

	port_codec_ready = 1;
	port_log("codec: bringup %d", ret);
	return ret;
}

struct device *port_codec_client_dev(void)
{
	return port_codec_ready ? &port_es8336_client.dev : NULL;
}

struct device *acpi_get_first_physical_node(struct acpi_device *adev)
{
	(void)adev;
	return port_codec_client_dev();
}

/*
 * HDMI / DMIC 在本机没有真实 codec；machine driver 的 dai link 仍要求能
 * 按名字找到 component 和 DAI，因此注册两个哑组件。
 */
#define PORT_DUMMY_FORMATS	(SNDRV_PCM_FMTBIT_S16_LE | \
				 SNDRV_PCM_FMTBIT_S24_LE | \
				 SNDRV_PCM_FMTBIT_S32_LE)

static struct device_driver port_hdmi_driver = {
	.name = "ehdaudio0D2",
};

static struct device port_hdmi_dev = {
	.init_name = "ehdaudio0D2",
	.driver = &port_hdmi_driver,
};

static struct snd_soc_dai_driver port_hdmi_dais[] = {
	{
		.name = "intel-hdmi-hifi1",
		.playback = {
			.stream_name = "iDisp1",
			.channels_min = 1,
			.channels_max = 8,
			.rates = SNDRV_PCM_RATE_48000,
			.formats = PORT_DUMMY_FORMATS,
		},
	},
	{
		.name = "intel-hdmi-hifi2",
		.playback = {
			.stream_name = "iDisp2",
			.channels_min = 1,
			.channels_max = 8,
			.rates = SNDRV_PCM_RATE_48000,
			.formats = PORT_DUMMY_FORMATS,
		},
	},
	{
		.name = "intel-hdmi-hifi3",
		.playback = {
			.stream_name = "iDisp3",
			.channels_min = 1,
			.channels_max = 8,
			.rates = SNDRV_PCM_RATE_48000,
			.formats = PORT_DUMMY_FORMATS,
		},
	},
};

static const struct snd_soc_component_driver port_hdmi_comp_drv = {
	.name = "ehdaudio0D2",
};

/*
 * machine driver 固定创建 3 个 HDMI BE link，CPU 侧 DAI 名为
 * iDisp1..3 Pin。本编译配置未打开 CONFIG_SND_SOC_SOF_HDA_AUDIO_CODEC，
 * skl_dai[] 里没有这几项，声卡 bind 会在 snd_soc_add_pcm_runtimes()
 * 因找不到 CPU DAI 而 EPROBE_DEFER，tplg 也就永远不加载。
 * 这里补上最小 DAI 描述（macOS 上 HDMI 不走 HDA codec）。
 */
static struct snd_soc_dai_driver port_hdmi_cpu_dais[] = {
	{
		.name = "iDisp1 Pin",
		.playback = {
			.channels_min = 1,
			.channels_max = 8,
			.rates = SNDRV_PCM_RATE_48000,
			.formats = PORT_DUMMY_FORMATS,
		},
	},
	{
		.name = "iDisp2 Pin",
		.playback = {
			.channels_min = 1,
			.channels_max = 8,
			.rates = SNDRV_PCM_RATE_48000,
			.formats = PORT_DUMMY_FORMATS,
		},
	},
	{
		.name = "iDisp3 Pin",
		.playback = {
			.channels_min = 1,
			.channels_max = 8,
			.rates = SNDRV_PCM_RATE_48000,
			.formats = PORT_DUMMY_FORMATS,
		},
	},
};

static void port_add_hdmi_cpu_dais(struct snd_sof_dev *sdev)
{
	static bool done;
	struct snd_soc_component *comp;
	int i;

	if (done || !sdev || !sdev->dev)
		return;
	comp = snd_soc_lookup_component(sdev->dev, NULL);

	if (!comp) {
		/* 此时 SOF 平台 component 还没注册（如 dmic-codec 等更早的
		 * platform_device_register_data 误触）：不能置 done，等真正
		 * machine 注册、component 就绪后再来这一次。 */
		port_log("upper: hdmi cpu dais: no platform component");
		return;
	}

	for (i = 0; i < ARRAY_SIZE(port_hdmi_cpu_dais); i++) {
		struct snd_soc_dai *dai;

		dai = snd_soc_register_dai(comp, &port_hdmi_cpu_dais[i], false);
		port_log("upper: hdmi cpu dai %s %s", port_hdmi_cpu_dais[i].name,
			 dai ? "ok" : "fail");
	}
	done = true;
}

/*
 * faux_device 是 Linux 在没有真实总线时创建“伪设备”的机制。
 * soc-utils.c 用它注册 snd-soc-dummy（tplg FE link 的 codec/platform），
 * macOS 没有对应实现，这里补上：分配 device、绑静态 driver、执行 probe。
 */
static struct device_driver port_faux_driver = {
	.name = "faux-device",
};

struct faux_device *faux_device_create_with_groups(const char *name,
		struct device *parent, const struct faux_device_ops *ops,
		const struct attribute_group **groups)
{
	struct faux_device *fdev;
	int ret;

	(void)groups;
	if (!name)
		return NULL;

	fdev = (struct faux_device *)port_kzalloc(sizeof(*fdev), 0);
	if (!fdev)
		return NULL;

	fdev->name = name;
	fdev->ops = ops;
	fdev->dev.init_name = name;
	fdev->dev.parent = parent;
	fdev->dev.driver = &port_faux_driver;

	if (ops && ops->probe) {
		ret = ops->probe(fdev);
		if (ret < 0) {
			port_log("faux: %s probe %d", name, ret);
			port_kfree(fdev);
			return NULL;
		}
	}

	return fdev;
}

struct faux_device *faux_device_create(const char *name, struct device *parent,
				       const struct faux_device_ops *ops)
{
	return faux_device_create_with_groups(name, parent, ops, NULL);
}

void faux_device_destroy(struct faux_device *fdev)
{
	if (!fdev)
		return;
	if (fdev->ops && fdev->ops->remove)
		fdev->ops->remove(fdev);
	port_kfree(fdev);
}

static void port_register_dummy_components(void)
{
	static int done;
	int ret;
	if (done)
		return;

	ret = snd_soc_register_component(&port_hdmi_dev, &port_hdmi_comp_drv,
					 port_hdmi_dais,
					 ARRAY_SIZE(port_hdmi_dais));
	port_log("upper: hdmi component %d", ret);

	/* DMIC 用上游 dmic.c 注册的真实组件（带 DMic widget），这里不再造哑组件 */

	done = 1;
}

/* ---- devres boundary: allocate the resource, ignore auto-release ---- */
void *devres_alloc(void (*release)(struct device *dev, void *res), size_t size, gfp_t flags)
{
	(void)release;
	return port_kzalloc(size, flags);
}
void devres_free(void *res)
{
	port_kfree(res);
}
void devres_add(struct device *dev, void *res)
{
	(void)dev;
	(void)res;
}
void *devres_remove(struct device *dev, void (*release)(struct device *, void *))
{
	(void)dev;
	(void)release;
	return NULL;
}
int devres_for_each_res(struct device *dev, void (*release)(struct device *, void *), void *data)
{
	(void)dev;
	(void)release;
	(void)data;
	return 0;
}
int devres_destroy(struct device *dev, void (*release)(struct device *, void *),
		   void *match, void *data)
{
	(void)dev; (void)release; (void)match; (void)data;
	return 0;
}

const struct dsp_arch_ops sof_xtensa_arch_ops = { 0 };

/* ---- macOS 设备模型边界：device_add / device_del / device_is_registered ----
 *
 * 上游 device_add() 把 struct device 挂进总线/驱动模型并触发
 * bus->probe/driver->probe。macOS 没有这套模型：端口设备（PCI 桥、
 * faux、codec client）都是手工构造，probe 由各 port 入口显式驱动
 * （见 port_sof_pci_driver 的绑定说明与 port_codec_bringup）。
 * 这里只做"登记"语义——翻 struct device.port_registered 位，
 * 让上游的 device_add(&card->card_dev) 等调用拿到返回值、以及
 * device_is_registered() 查询有确定答案。
 * ⚠️ 注意：不会真正回调 driver->probe，属已知降级；调用方若据此
 * 推断"已 probe"会拿不到 probe 才设置的字段。 */
int device_add(struct device *dev)
{
	if (!dev)
		return -EINVAL;
	dev->port_registered = 1;
	return 0;
}

void device_del(struct device *dev)
{
	if (dev)
		dev->port_registered = 0;
}

int device_is_registered(struct device *dev)
{
	return dev && dev->port_registered;
}

/* ============ ES8336 功放 / MCLK 粘合（port 侧硬件适配） ============ */
/*
 * 全栈切换为 6.14 原版后，机器驱动 asoc/intel/boards/sof_es8336.c 自行
 * probe 并通过 gpiod_get_optional(codec_dev, "speakers-enable", ...) 申请
 * 功放 GPIO（port_gpiolib 的 lookup 负责把它映射到 GPP_D 的 padcfg0）。
 * 这里不再自己 probe codec，只做两件 6.14 原版没有、本机硬件必需的事：
 *
 * 1) port_es8336_force_amp_on()：播放启动时直接使能功放、并修 MCLK 引脚。
 *    MCLK 修复是 MateBook 14 (ADL-P) 的无声根因：BIOS 把 GPP_D_19
 *    (I2S_MCLK1_OUT) 锁在 GPIO 模式(PMODE=0) 且 PADCFG 写了保护，MCLK
 *    不出引脚 → codec 无时钟。必须先解锁再改成 native function 2。
 *    （port_asoc_pcm_start 的 PLAYBACK 路径调用。）
 * 2) port_es8336_amp_raw()：读功放使能脚 PADCFG0，供 SOF-Pos 的 amp=
 *    属性做电平侦测（bit0 = TXSTATE）。
 *
 * 功放 GPIO 的 desc 不自己持有：port_gpiolib 的 lookup 在映射成功时
 * 缓存 "speakers-enable" 的 desc，这里经 port_gpio_get_speaker_gpio()
 * 取用；取不到（映射失败/未 probe）时 force_amp_on 只做 MCLK 修复，
 * amp_raw 返回 0xffffffff 标记值。
 */
extern struct gpio_desc *port_gpio_get_speaker_gpio(void);
extern void port_gpio_set_native(unsigned int padno, unsigned int pmode);
extern unsigned int port_gpio_dump_padcfg(unsigned int padno);
extern unsigned int port_gpio_dump_lock(unsigned int community_padno);
extern unsigned int port_gpio_dump_own(unsigned int community_padno);
extern unsigned int port_gpio_dump_padcfg1(unsigned int community_padno);
extern void port_gpio_unlock_pad(unsigned int gpp_offset);
extern unsigned int gpiod_padcfg_raw(const struct gpio_desc *g);

void port_es8336_force_amp_on(void)
{
	struct gpio_desc *g = port_gpio_get_speaker_gpio();

	if (g)
		gpiod_set_value_cansleep(g, 0);	/* active_low: 0 = 物理高 = 开 */
	else
		port_log("es8336: force-amp-on: no speaker gpio\n");

	/* MCLK 引脚修复：GPP_D_19（pad 51）先解锁（BIOS 锁了 PADCFG，
	 * 直接写会被忽略），再设为 native function 2。 */
	port_gpio_unlock_pad(19);
	port_gpio_set_native(51, 2);
	port_log("es8336: MCLK pin set native2, padcfg0=0x%08x",
		 port_gpio_dump_padcfg(51));

	/* 一次性 dump GPP_D 全组（pad 32-51）PMODE=0 的脚，供侦测
	 * SSP0 的 I2S 引脚是否也被 BIOS 配成 GPIO。 */
	{
		static bool s_dgrp_dumped;

		if (!s_dgrp_dumped) {
			unsigned int pad;

			s_dgrp_dumped = true;
			for (pad = 32; pad <= 51; pad++) {
				u32 v = port_gpio_dump_padcfg(pad);

				if (((v >> 10) & 0xf) == 0)
					port_log("gpio: GPP_D pad%u padcfg0=0x%08x PMODE=0(GPIO)",
						 pad, v);
			}
		}
	}
}

/*
 * GPP_D 组 I2S/MCLK 引脚 PMODE 位图（bit0..19 = pad32..51，1=native 非 GPIO）。
 * SSP0 的 MCLK/BCLK/SDCA/SDATA 都在 GPP_D：任何一个被 BIOS 留在 GPIO 模式
 * （PMODE=0），对应信号就不出引脚——MCLK 缺失 = codec 无时钟 = 配置全对
 * 仍无声；BCLK/SDATA 缺失 = I2S 无数据。一次性扫 20 个 pad（每个一次
 * p2sb padcfg 读，与 amp_raw 同类访问）。
 * ⚠️ 空指针风险：port_gpio_dump_padcfg 内部自理，返回 0 时按 GPIO 计。
 */
/*
 * GPP_D 组 pad32..51 的 PMODE+TXDIS 位图（一次遍历两信息）：
 *   bit(0..19)  = PMODE != 0（native 功能）
 *   bit(20..39) = GPIOTXDIS（bit9 置位 = 输出禁用 —— native 时钟/数据
 *                 方向的 pad 若 TXDIS=1，信号不出引脚，与 PMODE 无关）
 * SSP0 的 BCLK/FRM/TX 输出脚若 TXDIS=1 即无声（寄存器层面一切正常）。
 * ⚠️ 空指针风险：port_gpio_dump_padcfg 判空自理，0xffffffff 时两位都不置。
 */
unsigned int port_gppd_pmode_bitmap(void)
{
	unsigned int bitmap = 0, pad;

	for (pad = 32; pad <= 51; pad++) {
		u32 v = port_gpio_dump_padcfg(pad);
		u32 pmode = (v >> 10) & 0xf;

		if (v == 0xffffffffU)
			continue;
		if (pmode != 0)
			bitmap |= 1u << (pad - 32);
		if (v & 0x200)	/* PADCFG0.GPIOTXDIS */
			bitmap |= 1u << (20 + (pad - 32));
	}
	return bitmap;
}

/*
 * MCLK pad（GPP_D_19 → 社区 pad 51）的 PADCFG0 原始值与 PADCFGLOCK 原始值：
 * 经 SOF-Pos 持续发布，验证 native2 写入是否真正生效、pad 是否被 BIOS 锁。
 * ⚠️ 空指针风险：port_gpio_padcfg0/community 判空（helper 内自理）。
 */
unsigned int port_mclk_pad_raw(void)
{
	/* 现成导出函数：gpiolib 里读社区 pad 的 PADCFG0（判空自理） */
	return port_gpio_dump_padcfg(51);
}

unsigned int port_mclk_lock_raw(void)
{
	/* 现成导出函数：gpiolib 里读 GPP_D 组 PADCFGLOCK（判空自理） */
	return port_gpio_dump_lock(51);
}

unsigned int port_mclk_own_raw(void)
{
	/* gpiolib 导出函数：读 GPP_D_19 的 PADCFGOWN（host ownership） */
	return port_gpio_dump_own(51);
}

unsigned int port_mclk_pad1_raw(void)
{
	/* PADCFG1：bit31=PAD_LOCKED / bit30=PAD_LOCKED_TX（per-pad 锁回读） */
	return port_gpio_dump_padcfg1(51);
}

unsigned int port_mclk_unlock_result(void)
{
	/* force_amp_on 里 W1C 解锁后社区级 PADCFGLOCK 的读回值；0=未执行过 */
	extern unsigned int g_last_lockreg_after_unlock;

	return g_last_lockreg_after_unlock;
}

unsigned int port_es8336_amp_raw(void)
{
	struct gpio_desc *g = port_gpio_get_speaker_gpio();

	if (!g)
		return 0xffffffff;
	return gpiod_padcfg_raw(g);
}

/* ---- 触发/回复诊断计数器 ----
 * 全栈切到 6.14 原版后 alsa/ 与 asoc/ 是 pristine 副本，src/ 在
 * DPCM-BE/PCM/IPC 热路径上没有挂点，计数器暂无增点、恒 0；保留定义
 * 备用。需要重新武装时，应在 include/port 加最小钩子而不是改原版树。
 * （SRAM 全域扫描诊断已于 2026-12-20 12:55 应用户要求整体删除——
 *   周期性读活动 DSP 的 HP-SRAM 直通窗有挂起/panic 风险，且非必要。） */
unsigned int g_be_hw_count, g_be_trig_count;
int g_trig_reply_error, g_trig_reply_comp, g_trig_reply_cmd,
	g_trig_transport_ret;

/* ===================== ported SOF entry ===================== */
#include "../../alsa/sof-priv.h"
#include "../../alsa/ops.h"
#include "../../alsa/intel/hda.h"

extern struct snd_sof_dsp_ops sof_tgl_ops;
extern struct snd_soc_acpi_mach *hda_machine_select(struct snd_sof_dev *sdev);
extern void hda_set_mach_params(struct snd_soc_acpi_mach *mach,
				struct snd_sof_dev *sdev);
extern const struct sof_intel_dsp_desc tgl_chip_info;

int sof_tgl_ops_init(struct snd_sof_dev *sdev);
void port_set_pci(void *pci_dev, void *workloop, void *owner, void *irq);
void hda_dsp_remove(struct snd_sof_dev *sdev);
void hda_dsp_remove_late(struct snd_sof_dev *sdev);

/*
 * Platform descriptor for ADL-P, mirroring sof_intel_tgl_desc from
 * sof-pci-dev.c.  The firmware image is embedded in the kext and handed out by
 * port_request_firmware() under the name the driver requests.
 */
static const struct sof_dev_desc sof_adl_desc = {
	.machines = snd_soc_acpi_intel_adl_machines,
	.resindex_lpe_base = -1,
	.resindex_pcicfg_base = -1,
	.resindex_imr_base = 0,
	.irqindex_host_ipc = -1,
	.ipc_timeout = 500,
	.boot_timeout = 15000,
	.ops = &sof_tgl_ops,
	.ops_init = sof_tgl_ops_init,
	.chip_info = &tgl_chip_info,
	.default_fw_path = { "intel/sof", "intel/sof-ipc4" },
	.default_lib_path = { "intel/sof-tplg", "intel/sof-ipc4-lib" },
	.default_tplg_path = { "intel/sof-tplg", "intel/sof-ipc4-tplg" },
	.default_fw_filename = { "sof-adl.ri", "sof-adl-ipc4.ri" },
	.ipc_supported_mask = BIT(SOF_IPC_TYPE_3),
	.ipc_default = SOF_IPC_TYPE_3,
};

struct port_sof_ctx {
	struct pci_dev		pci;
	struct snd_sof_dev	*sdev;
	struct snd_sof_pdata	pdata;
	/* set only when the whole boot chain succeeded: a partially probed
	 * device must not be handed to hda_dsp_remove() */
	int			booted;
};

static struct port_sof_ctx g_ctx;

/*
 * 取当前 sdev。
 * snd_sof_device_probe() 在 probe 开头就 dev_set_drvdata(dev, sdev)，而
 * g_ctx.sdev 要等 probe 返回后才回填。boot 等待期被调用的 IPC 泵
 * （port_wait_poll -> port_sof_fw_state / 探测 / forge / dump）都在 probe
 * 内部执行，必须经 drvdata 取 sdev，否则泵拿到的是空指针、等待变空转。
 */
static struct snd_sof_dev *port_cur_sdev(void)
{
	if (!g_ctx.sdev) {
		struct snd_sof_dev *s =
			(struct snd_sof_dev *)dev_get_drvdata(&g_ctx.pci.dev);

		if (s)
			g_ctx.sdev = s;
	}
	return g_ctx.sdev;
}

/*
 * SOF machine 设备注册（snd_sof_machine_register → platform_device_register_data）
 * 时，SOF 平台 component 刚由 devm_snd_soc_register_component 登记完。
 * 编译未开 CONFIG_SND_SOC_SOF_HDA_AUDIO_CODEC 时原生 skl_dai[] 里没有
 * iDisp1-3 Pin（Linux 该宏是开的），而 machine 驱动（sof_es8336）固定建 3
 * 条 HDMI BE link —— 恰在这个原生时机把 iDisp CPU DAI 补挂到 SOF component
 * （仅首次），不是自造注册流程。
 */
static void port_machine_pre_probe(struct device *parent)
{
	if (parent != &g_ctx.pci.dev)
		return;
	port_add_hdmi_cpu_dais(port_cur_sdev());
}

/* 上一轮 boot 的泵差量状态不能带进来（第二轮探测/日志要重新开始） */
extern void port_pump_reset(void);

/* last boot stage reached, exported to IORegistry so it survives without logs */
int port_boot_step;

static void port_asoc_ssp_dump(const char *tag);

/*
 * IPC 现场快照：boot 失败/成功时各打一次，进 SOF-Log。
 * IPC3 的 FW_READY 走 HIPCT BUSY（DSP 置位 -> host 线程处理）；HIPCIE DONE
 * 是 host 发出请求后的 DSP ack。把五个寄存器和 dsp_box 头两个字一起打出来，
 * 就能区分"固件没发 FW_READY"（HIPCT BUSY=0 且 mailbox 空）和
 * "发了但 host 没处理"（HIPCT BUSY=1 / mailbox 有消息头）。
 * 只读，不改任何寄存器状态。
 */
/* 泵的 HIPCT 窥视：doorbell 置位与否（bit31 BUSY）区分"固件没发 FW_READY"
 * 与"发了但晚于等待窗口"。只读，无副作用。sdev/bar 不可用时返回 0——
 * 调用方（泵）把 0 当"未命中"处理，不会误报。 */
unsigned int port_ipc_hipct_peek(void)
{
	struct snd_sof_dev *sdev = port_cur_sdev();

	if (!sdev || !sdev->bar || !sdev->bar[HDA_DSP_BAR])
		return 0;
	return snd_sof_dsp_read(sdev, HDA_DSP_BAR, HDA_DSP_REG_HIPCT);
}

/*
 * boot 等待期的三件套采样（供泵做差量日志）：
 *   out[0] = ADSPCS    —— CRSTn（1=在 reset）/CSTALLn/CPAn
 *   out[1] = FW_TRACEP —— 主固件 trace point：增长=固件在跑
 *   out[2] = FW_STATUS —— 0x80004（FW/ROM 共享）
 * 实测固件 IPC server 活着（清 host BUSY）但 FW_READY 没发——tracep
 * 差量给出主固件初始化实际推进到哪里。任一来源不可用写 0xffffffff。
 */
void port_boot_status_peek(uint32_t out[3])
{
	struct snd_sof_dev *sdev = port_cur_sdev();

	out[0] = out[1] = out[2] = 0xffffffffU;

	if (!sdev || !sdev->bar || !sdev->bar[HDA_DSP_BAR])
		return;

	out[0] = snd_sof_dsp_read(sdev, HDA_DSP_BAR, HDA_DSP_REG_ADSPCS);
	out[1] = snd_sof_dsp_read(sdev, HDA_DSP_BAR,
				  HDA_DSP_SRAM_REG_FW_TRACEP);
	out[2] = snd_sof_dsp_read(sdev, HDA_DSP_BAR,
				  HDA_DSP_SRAM_REG_FW_STATUS);
}

/*
 * IPC 双向探测：boot 等待期 fw 的 FW_READY 迟迟不来时，host 主动发一条
 * IPC3 消息（cmd=FW_READY 0x70000000，i.MX93 平台存在 host->fw 的合法
 * 路径；cavs 对未知请求的回包也走 doorbell）。**必须写 CNL 布局**：
 * host->fw 消息寄存器 = HIPCIDR(0xd0)，BUSY=bit31；老布局的 0x48 在
 * ADL 上是废地址，早前的探测是假阳性。
 * 观测：
 *   HIPCIDR BUSY 被固件清掉        = host->DSP 方向通
 *   HIPCIDA(0xd4) DONE 位出现      = DSP->host reply 方向通
 * 返回编码：bit0=BUSY 被清，bit1=DONE 出现，0x100=发送前通道被占。
 */
unsigned int port_ipc_probe_send(void)
{
	struct snd_sof_dev *sdev = port_cur_sdev();
	uint32_t hipcidr, hipcida;
	unsigned long end;

	if (!sdev || !sdev->bar || !sdev->bar[HDA_DSP_BAR])
		return 0;

	hipcidr = snd_sof_dsp_read(sdev, HDA_DSP_BAR, CNL_DSP_REG_HIPCIDR);
	if (hipcidr & CNL_DSP_REG_HIPCIDR_BUSY)
		return 0x100;	/* 通道被占（历史消息未 ack），不发送 */

	snd_sof_dsp_write(sdev, HDA_DSP_BAR, CNL_DSP_REG_HIPCIDR,
			  CNL_DSP_REG_HIPCIDR_BUSY | 0x70000000U);

	/* 最多等 20ms 看 BUSY 被固件清掉（port_jiffies = 毫秒） */
	end = port_jiffies() + 20;
	while (port_jiffies() < end) {
		hipcidr = snd_sof_dsp_read(sdev, HDA_DSP_BAR,
					   CNL_DSP_REG_HIPCIDR);
		if (!(hipcidr & CNL_DSP_REG_HIPCIDR_BUSY))
			break;
	}

	hipcida = snd_sof_dsp_read(sdev, HDA_DSP_BAR, CNL_DSP_REG_HIPCIDA);

	return ((hipcidr & CNL_DSP_REG_HIPCIDR_BUSY) ? 0x0 : 0x1) |
	       ((hipcida & CNL_DSP_REG_HIPCIDA_DONE) ? 0x2 : 0x0);
}

/*
 * 工程解锁（第二版）：**直调 pristine 的 IPC rx 处理链**。
 * 第一版（写 HIPCTDR BUSY 伪造门铃）无效——HIPCTDR 的 BUSY 位由 DSP
 * 硬件置位、host 写被忽略（每次 forge 前读回都是 0 即证据）。
 * 现状：固件活着、IPC 桥双向通、FW_READY 已在 uplink mailbox
 * （size=0x6c cmd=0x70000000），唯独 notification 门铃不响（根因待查，
 * 同固件 Linux/MSI 正常）。
 * 解锁：host 直接走 snd_sof_ipc_msgs_rx 的等价调用
 * （sdev->ipc->ops->rx_msg = sof_ipc3_rx_msg）：从 dsp_box 读消息头与
 * 全文 -> sof_ipc3_do_rx_work -> cmd=FW_READY -> ipc3_fw_ready ->
 * READY_OK -> boot_wait 条件满足。幂等：!first_boot 时 fw_ready 直
 * 接 return 0。音频数据面走 DMA/SPIB 不依赖门铃。
 * 返回调用后的 fw_state（6=READY_OK 表示解锁成功）。
 */
int port_ipc_forge_ready(void)
{
	struct snd_sof_dev *sdev = port_cur_sdev();
	uint32_t mbox0, mbox1;

	if (!sdev || !sdev->ipc || !sdev->ipc->ops || !sdev->ipc->ops->rx_msg)
		return -1;
	if (sdev->fw_state != SOF_FW_BOOT_IN_PROGRESS)
		return -1;

	if (!sdev->bar[sdev->mailbox_bar])
		return -1;
	mbox0 = snd_sof_dsp_read(sdev, sdev->mailbox_bar,
				 sdev->dsp_box.offset);
	mbox1 = snd_sof_dsp_read(sdev, sdev->mailbox_bar,
				 sdev->dsp_box.offset + 4);
	/* FW_READY 签名：size=0x6c 且 cmd=SOF_IPC_FW_READY(0x70000000)。
	 * 两个条件同时满足才认，防止把残留/垃圾当 ready。 */
	if (mbox0 != 0x6c || mbox1 != 0x70000000U)
		return -1;

	port_log("forge: FW_READY in mbox, invoking rx_msg directly");
	sdev->ipc->ops->rx_msg(sdev);

	return (int)sdev->fw_state;
}

void port_ipc_regs_dump(const char *tag)
{
	struct snd_sof_dev *sdev = port_cur_sdev();
	uint32_t hipctdr, hipctda, hipcidr, hipcida, hipcctl, adspcs;
	uint32_t fsr, fw_status, tracep;
	uint32_t mbox0 = 0, mbox1 = 0, mbox2 = 0, mbox3 = 0;

	if (!sdev) {
		port_log("ipc-dump: %s: no sdev", tag);
		return;
	}

	/*
	 * ADL/TGL 用 CNL 布局（CNL_DSP_IPC_BASE=0xc0）：
	 *   HIPCTDR(0xc0)=fw->host notification BUSY  —— FW_READY 走这里
	 *   HIPCTDA(0xc4)=host ack / HIPCTDD(0xc8)=ext
	 *   HIPCIDR(0xd0)=host->fw 消息 / HIPCIDA(0xd4)=fw reply DONE
	 *   HIPCCTL(0xe8)=中断使能
	 * （0x40-0x50 是 SKL- 老布局，ADL 上不是 IPC 寄存器——早前 dump
	 *   读它们的 0 全是废数据，已纠正。）
	 */
	hipctdr = snd_sof_dsp_read(sdev, HDA_DSP_BAR, CNL_DSP_REG_HIPCTDR);
	hipctda = snd_sof_dsp_read(sdev, HDA_DSP_BAR, CNL_DSP_REG_HIPCTDA);
	hipcidr = snd_sof_dsp_read(sdev, HDA_DSP_BAR, CNL_DSP_REG_HIPCIDR);
	hipcida = snd_sof_dsp_read(sdev, HDA_DSP_BAR, CNL_DSP_REG_HIPCIDA);
	hipcctl = snd_sof_dsp_read(sdev, HDA_DSP_BAR, CNL_DSP_REG_HIPCCTL);
	adspcs  = snd_sof_dsp_read(sdev, HDA_DSP_BAR, HDA_DSP_REG_ADSPCS);

	/* FSR：0x80000=ROM/FW 状态，0x80004=FW status/ROM error，
	 * 0x80008=FW trace point——tracep 增长=主固件在跑 */
	fsr      = snd_sof_dsp_read(sdev, HDA_DSP_BAR,
				    HDA_DSP_SRAM_REG_ROM_STATUS);
	fw_status = snd_sof_dsp_read(sdev, HDA_DSP_BAR,
				     HDA_DSP_SRAM_REG_FW_STATUS);
	tracep   = snd_sof_dsp_read(sdev, HDA_DSP_BAR,
				    HDA_DSP_SRAM_REG_FW_TRACEP);

	/* dsp_box = DSP->host uplink mailbox（只读头 16 字节） */
	if (sdev->bar[sdev->mailbox_bar]) {
		mbox0 = snd_sof_dsp_read(sdev, sdev->mailbox_bar,
					 sdev->dsp_box.offset);
		mbox1 = snd_sof_dsp_read(sdev, sdev->mailbox_bar,
					 sdev->dsp_box.offset + 4);
		mbox2 = snd_sof_dsp_read(sdev, sdev->mailbox_bar,
					 sdev->dsp_box.offset + 8);
		mbox3 = snd_sof_dsp_read(sdev, sdev->mailbox_bar,
					 sdev->dsp_box.offset + 12);
	}

	/* 行太长会被 160 字节环形行截断：拆两条，寄存器一条、SRAM 一条 */
	port_log("ipc-dump: %s fw_state=%d ADSPCS=%08x HIPCTDR=%08x "
		 "HIPCTDA=%08x HIPCIDR=%08x HIPCIDA=%08x HIPCCTL=%08x",
		 tag, sdev->fw_state, adspcs, hipctdr, hipctda, hipcidr,
		 hipcida, hipcctl);
	port_log("ipc-dump2: %s FSR=%08x FWSTATUS=%08x TRACEP=%08x "
		 "mbox@%x=%08x %08x %08x %08x",
		 tag, fsr, fw_status, tracep,
		 (uint32_t)sdev->dsp_box.offset,
		 mbox0, mbox1, mbox2, mbox3);
}

/*
 * port 侧等效于 Linux PCI core + sof_pci_probe() 的最外层：
 *   1) 组装 pci_dev 外壳与 snd_sof_pdata（对齐 sof_pci_probe 的字段）；
 *   2) 做好 Linux 由 ACPI/I2C/initcall 完成的操作系统环境准备
 *      （I2C2 控制器、ES8336 client、snd-soc-dummy、哑 HDMI codec 组件）
 *      —— 这部分属"操作系统环境模拟"，不涉及 SOF 逻辑；
 *   3) 只调一次原生入口 snd_sof_device_probe(dev, pdata)。
 *
 * snd_sof_device_probe() 内部就是 Linux 完整的 probe 链：
 *   sof_init_sof_ops -> snd_sof_probe_early -> sof_probe_continue(
 *     sof_init_environment(snd_sof_probe, sof_machine_check,
 *                          sof_select_ipc_and_paths)
 *     -> snd_sof_new_platform_drv -> snd_sof_dbg_init -> snd_sof_ipc_init
 *     -> snd_sof_load_firmware -> snd_sof_run_firmware
 *     -> devm_snd_soc_register_component -> snd_sof_machine_register
 *     -> sof_register_clients)
 * 跑完的状态与 Linux 启动到用户界面后一致，不再手工复刻其中任何一步。
 *
 * （sdev 由 snd_sof_device_probe 内 devm_kzalloc + dev_set_drvdata 创建；
 *   probe 期间的 IPC 泵经 port_cur_sdev() 从 drvdata 取 sdev。）
 */
int port_sof_boot(void *pci_dev, void *workloop, void *owner, void *irq)
{
	struct port_sof_ctx *c = &g_ctx;
	int ret;

	(void)workloop;
	port_pump_reset();		/* 清上一轮 boot 的泵差量状态 */
	bzero(c, sizeof(*c));

	/* ---- 模拟 PCI core 填好的 pci_dev（Linux: pcim_enable_device 等） ---- */
	c->pci.dev.init_name = "0000:00:1f.3";
	c->pci.dev.driver = &port_sof_pci_driver;

	c->pci.iodevice = pci_dev;
	port_pci_read_config_word(&c->pci, 0x00, &c->pci.vendor);
	port_pci_read_config_word(&c->pci, 0x02, &c->pci.device);
	port_pci_read_config_word(&c->pci, 0x2c, &c->pci.subsystem_vendor);
	port_pci_read_config_word(&c->pci, 0x2e, &c->pci.subsystem_device);
	{
		u32 cc = 0;
		int rc = port_pci_read_config_dword(&c->pci, PCI_CLASS_REVISION, &cc);

		c->pci.class = (cc >> 8) & 0xffff00;
		port_log("diag: read class rc=%d cc=0x%08x class=0x%06x iodev=%p",
			 rc, cc, c->pci.class, pci_dev);
	}

	/* ---- pdata：对照 Linux sof_pci_probe() 组装 ---- */
	c->pdata.name = "0000:00:1f.3";
	c->pdata.desc = &sof_adl_desc;
	c->pdata.dev = &c->pci.dev;
	if (c->pci.subsystem_vendor != 0xffff) {
		c->pdata.subsystem_vendor = c->pci.subsystem_vendor;
		c->pdata.subsystem_device = c->pci.subsystem_device;
		c->pdata.subsystem_id_set = true;
	}
	c->pdata.ipc_file_profile_base.ipc_type = sof_adl_desc.ipc_default;

	port_set_pci(pci_dev, workloop, owner, irq);

	/* ---- 操作系统环境准备（Linux 由 ACPI/I2C/initcall 完成） ---- */
	{
		extern int snd_soc_util_init(void);
		int uret = snd_soc_util_init();

		port_log("env: soc util init %d", uret);
	}
	{
		int cret = sof_es8336_init(port_get_owner());

		port_log("env: es8336 i2c init %d", cret);
	}
	{
		int cret = port_codec_bringup();

		port_log("env: codec bringup %d", cret);
	}
	port_register_dummy_components();

	/* ---- 唯一原生入口：Linux sof_pci_probe() 里的那一句 ---- */
	port_boot_step = 10;
	port_log("entry: snd_sof_device_probe");
	ret = snd_sof_device_probe(&c->pci.dev, &c->pdata);

	c->sdev = (struct snd_sof_dev *)dev_get_drvdata(&c->pci.dev);
	if (ret < 0 || !c->sdev) {
		port_log("entry: snd_sof_device_probe failed ret=%d sdev=%p",
			 ret, c->sdev);
		return ret < 0 ? ret : -ENODEV;
	}

	port_boot_step = 18;
	c->booted = 1;
	port_ipc_regs_dump("boot-ok");
	port_log("entry: boot chain completed (fw_state=%d)", (int)c->sdev->fw_state);
	/*
	 * DSP 刚启动完、还没有任何 PCM 打开时的 SSP 窗口采样。
	 * 和播放时的采样对比，就能判断这块窗口是"一直读不到"，
	 * 还是"链路跑起来之后才被门控"。
	 */
	port_asoc_ssp_dump("post-boot");
	return 0;
}

int port_sof_fw_state(void)
{
	return port_cur_sdev() ? (int)g_ctx.sdev->fw_state : -1;
}

/* ============== IOAudioEngine <-> ASoC FE PCM 数据面桥 ============== */
/*
 * macOS 的 IOAudioEngine 只负责混合 float 样本并给出 start/stop/position。
 * 这里把 Linux ASoC 为 tplg 前端（PCM0P/PCM0C）准备好的回调原样跑一遍：
 *   open -> hw_params -> prepare -> trigger(START)
 * 缓冲区直接复用 IOAudio 的 DMA 环。ALSA 核心平时会先分配 runtime 缓冲和
 * 索引页，macOS 上没有这一步，所以由这里把 runtime 填成 Linux 代码需要的值。
 */

struct port_asoc_fe {
	struct snd_soc_pcm_runtime	*rtd;
	struct snd_pcm_substream	*substream;
	uint32_t			ring_bytes;
	uint64_t			last_lpib;
	uint64_t			acc_bytes;
	bool				last_valid;
	bool				opened;
	bool				running;
};

static struct port_asoc_fe g_asoc_fe[2];

int port_asoc_pcm_stop(int dir);
uint64_t port_asoc_pcm_position(int dir);
void port_asoc_pipeline_snapshot(char *buf, size_t size);

static snd_pcm_format_t port_asoc_format(unsigned int valid_bits)
{
	if (valid_bits <= 16)
		return SNDRV_PCM_FORMAT_S16_LE;
	if (valid_bits <= 24)
		return SNDRV_PCM_FORMAT_S24_LE;

	return SNDRV_PCM_FORMAT_S32_LE;
}

static const char *port_asoc_dir_name(int dir)
{
	return dir == SNDRV_PCM_STREAM_PLAYBACK ? "playback" : "capture";
}

static struct snd_soc_pcm_runtime *port_asoc_find_fe(int dir)
{
	/*
	 * 播放走 PCM0P → SSP1.OUT（ES8336 扬声器）。
	 * 采集走板载 DMIC：优先 PCM1C → DMIC0.IN；拓扑里没有该 FE 时再退到
	 * PCM2C → DMIC1.IN，最后才是 PCM0C → SSP1.IN（ES8336/耳麦）。
	 */
	static const char *const cap_want[] = { "PCM1C", "PCM2C", "PCM0C" };
	const char *want = dir == SNDRV_PCM_STREAM_PLAYBACK ? "PCM0P" : NULL;
	struct snd_soc_pcm_runtime *rtd;
	struct snd_soc_component *comp;
	struct snd_soc_card *card;
	int i, nwant = dir == SNDRV_PCM_STREAM_PLAYBACK ? 1 : 3;

	if (!g_ctx.sdev)
		return NULL;

	comp = g_ctx.sdev->component;
	if (!comp)
		comp = snd_soc_lookup_component(g_ctx.sdev->dev, NULL);
	if (!comp || !comp->card)
		return NULL;
	card = comp->card;

	/* 按偏好顺序查找，不能依赖 rtd_list 的排列顺序 */
	for (i = 0; i < nwant; i++) {
		const char *name = want ? want : cap_want[i];

		list_for_each_entry(rtd, &card->rtd_list, list) {
			if (!rtd->dai_link->dynamic || rtd->dai_link->no_pcm)
				continue;
			if (!rtd->pcm || !rtd->pcm->streams[dir].substream)
				continue;

			if ((rtd->dai_link->name &&
			     !strcmp(rtd->dai_link->name, name)) ||
			    (rtd->dai_link->stream_name &&
			     !strcmp(rtd->dai_link->stream_name, name)))
				return rtd;
		}
	}

	/* 拓扑里没有预期名字时，退到第一个可用的动态 FE */
	list_for_each_entry(rtd, &card->rtd_list, list) {
		if (!rtd->dai_link->dynamic || rtd->dai_link->no_pcm)
			continue;
		if (!rtd->pcm || !rtd->pcm->streams[dir].substream)
			continue;

		return rtd;
	}

	return NULL;
}

static void port_asoc_interval(struct snd_pcm_hw_params *params,
			       snd_pcm_hw_param_t var, unsigned int value)
{
	struct snd_interval *i = hw_param_interval(params, var);

	i->min = value;
	i->max = value;
	i->integer = 1;
}

static void port_asoc_params_init(struct snd_pcm_hw_params *params,
				  unsigned int rate, unsigned int channels,
				  unsigned int valid_bits, unsigned int container_bits,
				  unsigned int buffer_bytes, unsigned int period_bytes)
{
	unsigned int frame_bytes = channels * (container_bits / 8);
	unsigned int k;

	memset(params, 0, sizeof(*params));

	/*
	 * 等同 libasound 的 snd_pcm_hw_params_any()：先把所有 mask/interval
	 * 置成"任意"，再收紧到目标配置。原生 snd_pcm_hw_params 走
	 * snd_pcm_hw_refine → constrain_mask_params：任一 mask 为空直接 -EINVAL。
	 */
	for (k = SNDRV_PCM_HW_PARAM_FIRST_MASK;
	     k <= SNDRV_PCM_HW_PARAM_LAST_MASK; k++)
		snd_mask_any(hw_param_mask(params, k));
	for (k = SNDRV_PCM_HW_PARAM_FIRST_INTERVAL;
	     k <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL; k++)
		snd_interval_any(hw_param_interval(params, k));

	snd_mask_set_format(hw_param_mask(params, SNDRV_PCM_HW_PARAM_FORMAT),
			    port_asoc_format(valid_bits));
	port_asoc_interval(params, SNDRV_PCM_HW_PARAM_CHANNELS, channels);
	port_asoc_interval(params, SNDRV_PCM_HW_PARAM_RATE, rate);
	/*
	 * SAMPLE_BITS 是每个样本的容器物理位宽（S24_LE 在 32 位容器里 = 32），
	 * 不是有效位深 24：原生约束规则要求 SAMPLE_BITS == 格式物理位宽、
	 * FRAME_BITS == SAMPLE_BITS*channels，填 24 会让 refine 直接 -EINVAL。
	 * 有效位深（24）由 fixup_unreferenced_params 从格式 width 推 msbits。
	 */
	port_asoc_interval(params, SNDRV_PCM_HW_PARAM_SAMPLE_BITS, container_bits);
	port_asoc_interval(params, SNDRV_PCM_HW_PARAM_FRAME_BITS,
			   container_bits * channels);
	port_asoc_interval(params, SNDRV_PCM_HW_PARAM_PERIOD_BYTES, period_bytes);
	port_asoc_interval(params, SNDRV_PCM_HW_PARAM_BUFFER_BYTES, buffer_bytes);

	if (frame_bytes) {
		port_asoc_interval(params, SNDRV_PCM_HW_PARAM_PERIOD_SIZE,
				   period_bytes / frame_bytes);
		port_asoc_interval(params, SNDRV_PCM_HW_PARAM_BUFFER_SIZE,
				   buffer_bytes / frame_bytes);
	}
	if (period_bytes)
		port_asoc_interval(params, SNDRV_PCM_HW_PARAM_PERIODS,
				   buffer_bytes / period_bytes);

	params->rate_num = rate;
	params->rate_den = 1;
}

static int port_asoc_pcm_start_inner(int dir, unsigned int rate,
				     unsigned int channels, unsigned int valid_bits,
				     unsigned int container_bits, void *vaddr,
				     uint64_t paddr, unsigned int bytes,
				     unsigned int period_bytes)
{
	struct port_asoc_fe *fe;
	struct snd_soc_pcm_runtime *rtd;
	struct snd_pcm_substream *substream = NULL;
	struct snd_pcm_hw_params params;
	struct file file;
	unsigned int frame_bytes;
	int ret;

	if (dir != SNDRV_PCM_STREAM_PLAYBACK && dir != SNDRV_PCM_STREAM_CAPTURE)
		return -EINVAL;
	if (!channels || !container_bits || !bytes || !vaddr)
		return -EINVAL;

	frame_bytes = channels * (container_bits / 8);
	if (!frame_bytes)
		return -EINVAL;

	fe = &g_asoc_fe[dir];
	if (fe->opened)
		(void)port_asoc_pcm_stop(dir);

	if (!period_bytes || period_bytes > bytes)
		period_bytes = bytes / 2;
	period_bytes -= period_bytes % frame_bytes;
	if (!period_bytes)
		period_bytes = frame_bytes;

	rtd = port_asoc_find_fe(dir);
	if (!rtd) {
		port_log("asoc: no %s FE pcm", port_asoc_dir_name(dir));
		return -ENODEV;
	}

	/*
	 * 与 Linux 用户态 aplay/arecord 走到内核后的原生 ALSA API 序列一致：
	 *   snd_pcm_open_substream → snd_pcm_kernel_ioctl(HW_PARAMS)
	 *   → snd_pcm_kernel_ioctl(PREPARE) → snd_pcm_kernel_ioctl(START)
	 * 停止走 snd_pcm_release_substream（内部 drop→hw_free→close→detach）。
	 * runtime（status/control 页、hw 约束、state 机）全部由 ALSA 核心
	 * 分配/推进，不再手填 snd_pcm_runtime、不再直调 substream->ops。
	 */
	memset(&file, 0, sizeof(file));
	ret = snd_pcm_open_substream(rtd->pcm, dir, &file, &substream);
	if (ret < 0) {
		port_log("asoc: %s open_substream %d",
			 port_asoc_dir_name(dir), ret);
		return ret;
	}

	/*
	 * IOAudio 的 DMA 环就是这块 PCM 的缓冲：填进 substream->dma_buffer。
	 * hw_params 里 snd_pcm_lib_malloc_pages() 见 area/bytes 足够会直接采用
	 * 它，并由 snd_pcm_set_runtime_buffer() 回填 runtime->dma_area/dma_addr。
	 */
	substream->dma_buffer.area = (unsigned char *)vaddr;
	substream->dma_buffer.addr = (dma_addr_t)paddr;
	substream->dma_buffer.bytes = bytes;
	/*
	 * 这块缓冲是 IOAudio 的物理连续 DMA 环，不是 ALSA 按 DEV_SG 自己分配的：
	 * 若沿用 sof_pcm_new 里设的 SNDRV_DMA_TYPE_DEV_SG，hw_params 组 BDL 时
	 * snd_sgbuf_get_addr() 会走 sg_ops → snd_dma_noncontig_get_addr()，
	 * 解引用为空的 dmab->private_data（sg_table）直接 panic。
	 * 改成线性 DEV 类型后地址按 dmab->addr + offset 计算，free 路径因
	 * dma_buffer_p == &substream->dma_buffer 也不会释放环内存。
	 */
	substream->dma_buffer.dev.type = SNDRV_DMA_TYPE_DEV;

	/*
	 * ⚠️ 关键（2026-12-20 15:1x，无声终极根因）：我们绕过了受管缓冲分配
	 * （snd_pcm_set_managed_buffer* 被端口空掉，IOAudio 环本身就是缓冲），
	 * 必须手动镜像"受管分配刚完成"的 runtime 状态：
	 *   runtime->dma_buffer_p / dma_area / dma_addr / dma_bytes
	 *   runtime->buffer_changed = true
	 * 否则 sof_pcm_hw_params 里 `if (runtime->buffer_changed)` 不成立，
	 * create_page_table() 永远不跑 → 音频流页表从未生成（实测本 boot
	 * 只有 trace 的页表生成过）→ 固件网关读到页表缓冲里的陈旧内容
	 * → DMA 随机寻址（LPIB 倒退/跳变、dpib=lpib+768 恒差）→ 管线饿死
	 * → 双向无声。
	 */
	{
		struct snd_pcm_runtime *rt = substream->runtime;

		if (!rt)
			return -ENODEV;
		/*
		 * 缓冲由 IOAudio 自管：清掉受管标志，核心的 HW_PARAMS ioctl
		 * 就不会再走 snd_pcm_lib_malloc_pages()（它见缓冲已合适会采用
		 * 并返回 0 → buffer_changed = (0>0) = false 把我们的置位覆盖掉，
		 * 上一版正是这样又丢了一次页表）。清掉后 buffer_changed 保持
		 * true，sof_pcm_hw_params 必然生成页表。
		 * free 侧：dma_buffer_p == &substream->dma_buffer 时原生守卫
		 * 不会释放 IOAudio 环，安全。
		 */
		substream->managed_buffer_alloc = 0;
		rt->buffer_changed = true;
		rt->dma_buffer_p = &substream->dma_buffer;
		rt->dma_area = substream->dma_buffer.area;
		rt->dma_addr = substream->dma_buffer.addr;
		rt->dma_bytes = substream->dma_buffer.bytes;
	}

	port_asoc_params_init(&params, rate, channels, valid_bits, container_bits,
			      bytes, period_bytes);

	ret = snd_pcm_kernel_ioctl(substream, SNDRV_PCM_IOCTL_HW_PARAMS, &params);
	if (ret < 0) {
		struct snd_pcm_hw_params dbg = params;
		int dr;

		dbg.rmask = ~0U;
		dr = snd_pcm_hw_refine(substream, &dbg);
		port_log("asoc: %s hw_params %d (diag: state=%d refine=%d "
			 "fmt=%u ch=%u rate=%u rates=%x)",
			 port_asoc_dir_name(dir), ret,
			 (int)substream->runtime->state, dr,
			 snd_mask_min(hw_param_mask(&dbg, SNDRV_PCM_HW_PARAM_FORMAT)),
			 snd_interval_value(hw_param_interval(&dbg, SNDRV_PCM_HW_PARAM_CHANNELS)),
			 snd_interval_value(hw_param_interval(&dbg, SNDRV_PCM_HW_PARAM_RATE)),
			 substream->runtime->hw.rates);
		goto err_release;
	}

	/*
	 * 环的数据生产/消费完全由 IOAudio 与 DSP 衔接，ALSA 侧没有用户态
	 * write()/read() 推进 appl_ptr。默认 stop_threshold == buffer_size
	 * 会在硬件指针领先约半环后判 underrun/xrun（avail >= stop_threshold）
	 * → __snd_pcm_xrun → STOP trigger → hda_dsp_stream_hw_free 把刚启动
	 * 的流 reset（实测启动约 20ms 后 SD_CTL 被清成 0x40000、LPIB 归零，
	 * 两路都不出声）。把 stop_threshold 设为 boundary：playback/capture
	 * 的 avail 永远 < boundary，ALSA 不再判 xrun，流保持 RUNNING。
	 */
	{
		struct snd_pcm_runtime *rt = substream->runtime;
		struct snd_pcm_sw_params sw;

		memset(&sw, 0, sizeof(sw));
		sw.tstamp_mode = SNDRV_PCM_TSTAMP_NONE;
		sw.period_step = 1;
		sw.avail_min = rt->period_size ? rt->period_size : 1;
		sw.start_threshold = 1;
		sw.stop_threshold = rt->boundary;
		sw.silence_threshold = 0;
		sw.silence_size = 0;

		ret = snd_pcm_kernel_ioctl(substream,
					   SNDRV_PCM_IOCTL_SW_PARAMS, &sw);
		if (ret < 0) {
			port_log("asoc: %s sw_params %d",
				 port_asoc_dir_name(dir), ret);
			goto err_release;
		}
	}

	ret = snd_pcm_kernel_ioctl(substream, SNDRV_PCM_IOCTL_PREPARE, NULL);
	if (ret < 0) {
		port_log("asoc: %s prepare %d",
			 port_asoc_dir_name(dir), ret);
		goto err_release;
	}

	/*
	 * 此播放环由 IOAudio 直接写内存，内核里没有 write() 去推进 appl_ptr；
	 * 而 snd_pcm_pre_start() 在 START 前要求播放流已有排队帧
	 * (snd_pcm_playback_data)，appl_ptr == hw_ptr 时直接 -EPIPE(-32)。
	 * 环里本来就有内容，把 appl_ptr 推进半个环表示已排队的数据。
	 */
	if (dir == SNDRV_PCM_STREAM_PLAYBACK && substream->runtime) {
		struct snd_pcm_runtime *rt = substream->runtime;

		if (rt->control && rt->status && rt->boundary &&
		    rt->buffer_size < rt->boundary) {
			snd_pcm_uframes_t pos = rt->status->hw_ptr +
						rt->buffer_size / 2;

			if (pos >= rt->boundary)
				pos -= rt->boundary;
			rt->control->appl_ptr = pos;
		}
	}

	ret = snd_pcm_kernel_ioctl(substream, SNDRV_PCM_IOCTL_START, NULL);
	if (ret < 0) {
		port_log("asoc: %s start %d", port_asoc_dir_name(dir), ret);
		goto err_release;
	}

	fe->rtd = rtd;
	fe->substream = substream;
	fe->ring_bytes = bytes;
	fe->last_lpib = 0;
	fe->acc_bytes = 0;
	fe->last_valid = false;
	fe->opened = true;
	fe->running = true;

	port_log("asoc: %s started (%u Hz, %u ch, %u/%u bit) fe=%s",
		 port_asoc_dir_name(dir), rate, channels, valid_bits,
		 container_bits,
		 rtd->dai_link->name ? rtd->dai_link->name : "?");

	return 0;

err_release:
	snd_pcm_release_substream(substream);
	return ret;
}

/* 数据面操作期间的 IPC 需要自驱动线程化中断，见 port_wait_poll() */
int port_asoc_pcm_start(int dir, unsigned int rate, unsigned int channels,
			unsigned int valid_bits, unsigned int container_bits,
			void *vaddr, uint64_t paddr, unsigned int bytes,
			unsigned int period_bytes)
{
	int ret;

	port_wait_pump_enter();
	ret = port_asoc_pcm_start_inner(dir, rate, channels, valid_bits,
					container_bits, vaddr, paddr, bytes,
					period_bytes);
	port_wait_pump_leave();

	/*
	 * 播放启动成功后只保留本机硬件 quirk（BIOS 把 MCLK/功放脚锁成 GPIO，
	 * 见 port_es8336_force_amp_on）。test tone 注入已去掉：现在走原生
	 * ALSA API，样本由 IOAudio 的 DMA 环提供，不能覆盖环内容。
	 */
	if (ret == 0 && dir == SNDRV_PCM_STREAM_PLAYBACK) {
		extern void port_es8336_force_amp_on(void);

		port_es8336_force_amp_on();
	}
return ret;
}

static int port_asoc_pcm_stop_inner(int dir)
{
	struct port_asoc_fe *fe;
	struct snd_pcm_substream *substream;

	if (dir != SNDRV_PCM_STREAM_PLAYBACK && dir != SNDRV_PCM_STREAM_CAPTURE)
		return -EINVAL;

	fe = &g_asoc_fe[dir];
	if (!fe->opened && !fe->substream)
		return 0;

	substream = fe->substream;
	if (substream)
		/* 原生 close：drop(STOP) → hw_free → ops->close → detach/free runtime */
		snd_pcm_release_substream(substream);

	fe->running = false;
	fe->opened = false;
	fe->rtd = NULL;
	fe->substream = NULL;
	port_log("asoc: %s stopped", port_asoc_dir_name(dir));
	return 0;
}

int port_asoc_pcm_stop(int dir)
{
	int ret;

	port_wait_pump_enter();
	ret = port_asoc_pcm_stop_inner(dir);
	port_wait_pump_leave();

	return ret;
}

/*
 * 关机/卸载专用：只清 SDn 的 RUN 和中断位，不调用任何 ASoC/IPC 回调。
 * 关机阶段 workloop 与 IPC 锁可能已经不再被调度，任何同步等待都会把
 * 电源关断流程挂住（表现为关机后指示灯常亮、机器“灌不下去”）。
 */
int port_asoc_pcm_quiesce(int dir)
{
	struct port_asoc_fe *fe;
	struct hdac_stream *hstream;
	uint32_t sd;

	if (dir != SNDRV_PCM_STREAM_PLAYBACK && dir != SNDRV_PCM_STREAM_CAPTURE)
		return -EINVAL;

	fe = &g_asoc_fe[dir];

	hstream = (fe->substream && fe->substream->runtime) ?
		  fe->substream->runtime->private_data : NULL;

	if (hstream && g_ctx.sdev) {
		sd = SOF_STREAM_SD_OFFSET(hstream);

		snd_sof_dsp_update_bits(g_ctx.sdev, HDA_DSP_HDA_BAR, sd,
					SOF_HDA_SD_CTL_DMA_START |
					SOF_HDA_CL_DMA_SD_INT_MASK, 0);
		snd_sof_dsp_update_bits(g_ctx.sdev, HDA_DSP_HDA_BAR,
					SOF_HDA_INTCTL,
					1U << hstream->index, 0);
		hstream->running = false;

		port_log("asoc: %s quiesced (idx=%u)",
			 port_asoc_dir_name(dir), hstream->index);
	}

	fe->running = false;
	fe->opened = false;
	fe->rtd = NULL;
	fe->substream = NULL;
	return 0;
}

/*
 * audio-link（SSP/DMIC）寄存器窗口是否真的在应答。
 *
 * 背景：SSP 三个寄存器同时读到 0xffffffff 时有两种完全不同的原因，不能
 * 混为一谈：
 *   (a) 端口没使能 —— 真实复位值是 sscr0=0x00000307 这种形态，不可能全 1；
 *   (b) 这块窗口没有被硬件解码/没上电 —— 无人应答，读回来就是全 1。
 * 所以必须把同一次调用里的“已知可用地址”一起打出来当见证点：
 *   SHIM(0x0)、HIPCT(IPC 区)、SRAM 窗口(0x80000) 都正常 -> BAR4 是通的；
 *   而 0x10000/0x11000 全 1 -> audio-link 窗口没响应，问题不在 SSP 配置。
 *
 * 另外这里显式判一次 SSE/SCLKDIR/SFRMDIR，避免再靠人工按位读十六进制。
 */
static void port_asoc_ssp_dump(const char *tag)
{
	struct snd_sof_dev *sdev = port_cur_sdev();
	const struct sof_intel_dsp_desc *chip;
	uint32_t base, shim, hipct, sram;
	uint32_t s0, s0c, s1, s1c, s1s;

	if (!sdev || !sdev->pdata)
		return;

	chip = get_chip_info(sdev->pdata);
	if (!chip || !chip->ssp_base_offset) {
		port_log("asoc: %s ssp: no chip info", tag);
		return;
	}

	base = (uint32_t)chip->ssp_base_offset;

	/* 见证点：BAR4 通不通、DSP 在不在跑 */
	shim = snd_sof_dsp_read(sdev, HDA_DSP_BAR, 0x00);
	hipct = snd_sof_dsp_read(sdev, HDA_DSP_BAR, HDA_DSP_REG_HIPCT);
	sram = snd_sof_dsp_read(sdev, HDA_DSP_BAR, SRAM_WINDOW_OFFSET(0));

	s0 = snd_sof_dsp_read(sdev, HDA_DSP_BAR, base);
	s0c = snd_sof_dsp_read(sdev, HDA_DSP_BAR, base + SSP_SSC1_OFFSET);
	s1 = snd_sof_dsp_read(sdev, HDA_DSP_BAR, base + SSP_DEV_MEM_SIZE);
	s1c = snd_sof_dsp_read(sdev, HDA_DSP_BAR,
			       base + SSP_DEV_MEM_SIZE + SSP_SSC1_OFFSET);
	s1s = snd_sof_dsp_read(sdev, HDA_DSP_BAR,
			       base + SSP_DEV_MEM_SIZE + 0x08);

	port_log("asoc: %s bar4=%p shim=%08x hipct=%08x sram=%08x",
		 tag, sdev->bar[HDA_DSP_BAR], shim, hipct, sram);

	if (s1 == 0xffffffffU && s1c == 0xffffffffU && s1s == 0xffffffffU) {
		/*
		 * 整块窗口扫一遍：0x10000 起每 4KB 一个点，共 0x20000 范围
		 * （SSP0-5 / DMIC0-1 / GPIO 都在这段）。x=应答，.=全 1。
		 * 这样可以区分“只有 SSP1 被单独门控”和“整个 audio-link 窗口
		 * 主机侧根本不可见”。
		 */
		char map[0x24];
		uint32_t i;

		for (i = 0; i < 0x20; i++) {
			uint32_t v = snd_sof_dsp_read(sdev, HDA_DSP_BAR,
						      0x10000 + (i << 12));

			map[i] = (v == 0xffffffffU) ? '.' : 'x';
		}
		map[i] = 0;

		port_log("asoc: %s ssp1: no response (ssp0=%08x/%08x) "
			 "link 0x10000..0x2ffff=[%s] (x=alive)",
			 tag, s0, s0c, map);
		return;
	}

	/* SSSR: bit0 TFE(发送 FIFO 空) bit1 TNF bit2 RNE bit3 RFE bit4 BSY */
	port_log("asoc: %s ssp1 sscr0=%08x sscr1=%08x sssr=%08x", tag, s1, s1c, s1s);
	port_log("asoc: %s ssp1 sse=%u bclk=%s fsync=%s tfe=%u bsy=%u "
		 "(ssp0 sscr0=%08x sscr1=%08x)",
		 tag, !!(s1c & BIT(1)),
		 (s1c & SSP_SET_SCLK_CONSUMER) ? "consumer" : "provider",
		 (s1c & SSP_SET_SFRM_CONSUMER) ? "consumer" : "provider",
		 s1s & BIT(0), !!(s1s & BIT(4)), s0, s0c);
}

/*
 * 一次性把 FE 的 SDn 寄存器、BDL 以及 FW 侧位置打进日志环。
 * 排查“IOAudio 在写、SDn 却不动”这类问题时直接看这一行即可。
 */
void port_asoc_pcm_debug(int dir)
{
	struct port_asoc_fe *fe;
	struct hdac_stream *hstream;
	struct sof_intel_dsp_bdl *bdl;
	struct snd_sof_pcm *spcm = NULL;
	uint32_t sd, ctl, sts, lpib, cbl, lvi, bdlpl, bdlpu, b0 = 0, b0sz = 0;
	uint32_t fw_pos = 0;
	uint64_t pos;

	if (dir != SNDRV_PCM_STREAM_PLAYBACK && dir != SNDRV_PCM_STREAM_CAPTURE)
		return;

	fe = &g_asoc_fe[dir];
	if (!fe->running || !fe->substream || !fe->substream->runtime ||
	    !g_ctx.sdev)
		return;

	hstream = fe->substream->runtime->private_data;
	if (!hstream)
		return;

	sd = SOF_STREAM_SD_OFFSET(hstream);
	ctl = snd_sof_dsp_read(g_ctx.sdev, HDA_DSP_HDA_BAR, sd);
	/* SD_STS 是 offset 0x3 的字节，32 位读 CTL 时它在最高字节 */
	sts = (ctl >> 24) & 0xff;
	lpib = snd_sof_dsp_read(g_ctx.sdev, HDA_DSP_HDA_BAR,
				sd + SOF_HDA_ADSP_REG_SD_LPIB);
	cbl = snd_sof_dsp_read(g_ctx.sdev, HDA_DSP_HDA_BAR,
			       sd + SOF_HDA_ADSP_REG_SD_CBL);
	lvi = snd_sof_dsp_read(g_ctx.sdev, HDA_DSP_HDA_BAR,
			       sd + SOF_HDA_ADSP_REG_SD_LVI) & 0xffff;
	bdlpl = snd_sof_dsp_read(g_ctx.sdev, HDA_DSP_HDA_BAR,
				 sd + SOF_HDA_ADSP_REG_SD_BDLPL);
	bdlpu = snd_sof_dsp_read(g_ctx.sdev, HDA_DSP_HDA_BAR,
				 sd + SOF_HDA_ADSP_REG_SD_BDLPU);
	if (hstream->bdl.area) {
		bdl = (struct sof_intel_dsp_bdl *)hstream->bdl.area;
		b0 = (uint32_t)bdl->addr_l;
		b0sz = (uint32_t)bdl->size;
	}
	if (g_ctx.sdev->component) {
		spcm = snd_sof_find_spcm_dai(g_ctx.sdev->component, fe->rtd);

		/*
		 * 直接从位置邮箱读固件写入的 host_posn：它才代表固件侧
		 * 主机网关有没有真的在搬运数据（LPIB 只反映 HDA 链路侧）。
		 */
		{
			struct sof_intel_hda_stream *hda_stream =
				container_of(hstream, struct sof_intel_hda_stream,
					     hext_stream.hstream);

			if (hda_stream->sof_intel_stream.posn_offset) {
				struct sof_ipc_stream_posn posn;

				sof_mailbox_read(g_ctx.sdev,
						 hda_stream->sof_intel_stream.posn_offset,
						 &posn, sizeof(posn));
				fw_pos = posn.host_posn;
			}
		}

		/* FE 的 connected widget 列表里到底有没有 DAI widget */
		if (spcm && spcm->stream[dir].list) {
			struct snd_soc_dapm_widget_list *wl =
				spcm->stream[dir].list;
			char names[160];
			int wi, noff = 0;

			names[0] = 0;
			for (wi = 0; wi < wl->num_widgets && noff < 140; wi++) {
				struct snd_soc_dapm_widget *w = wl->widgets[wi];

				if (w->id == snd_soc_dapm_dai_in ||
				    w->id == snd_soc_dapm_dai_out)
					noff += snprintf(names + noff,
							 sizeof(names) - noff,
							 "%s,", w->name);
			}
			port_log("asoc: %s FE list DAI widgets: [%s]",
				 port_asoc_dir_name(dir), names);
		}

		/*
		 * SSP1 端口寄存器：SSCR0(0x00)/SSCR1(0x04)/SSSR(0x08)。
		 * 单独读这三个寄存器无法区分“端口没使能”和“整个 audio-link
		 * 窗口没响应”，所以和见证点一起打（见 port_asoc_ssp_dump）。
		 */
		if (dir == SNDRV_PCM_STREAM_PLAYBACK)
			port_asoc_ssp_dump("playback");
	}
	pos = port_asoc_pcm_position(dir);

	{
		/*
		 * PPCTL 决定 DSP 侧是否与主机 DMA 解耦（PROCEN）并开启处理管道
		 * （GPROCEN）。主机 DMA 已 RUN 但 LPIB 不走时，这两项是首要嫌疑。
		 */
		uint32_t ppctl = 0;
		uint32_t gcap;
		int ppcap = g_ctx.sdev->bar[HDA_DSP_PP_BAR] != NULL;

		if (ppcap)
			ppctl = snd_sof_dsp_read(g_ctx.sdev, HDA_DSP_PP_BAR,
						 SOF_HDA_REG_PP_PPCTL);
		gcap = snd_sof_dsp_read(g_ctx.sdev, HDA_DSP_HDA_BAR, SOF_HDA_GCAP);

		port_log("asoc: %s idx=%u tag=%u ctl=%08x sts=%02x lpib=%u cbl=%u lvi=%u "
			 "bdl=%08x%08x b0=%08x/%u pos=%llu fw=%u ppcap=%d ppctl=%08x "
			 "gcap=%08x",
			 port_asoc_dir_name(dir), hstream->index, hstream->stream_tag,
			 ctl, sts, lpib, cbl, lvi, bdlpu, bdlpl, b0, b0sz,
			 (unsigned long long)pos, fw_pos, ppcap, ppctl, gcap);
	}
}

uint64_t port_asoc_pcm_position(int dir)
{
	struct port_asoc_fe *fe;
	struct hdac_stream *hstream;
	uint32_t lpib;

	if (dir != SNDRV_PCM_STREAM_PLAYBACK && dir != SNDRV_PCM_STREAM_CAPTURE)
		return 0;

	fe = &g_asoc_fe[dir];
	if (!fe->running || !fe->substream || !fe->substream->runtime ||
	    !g_ctx.sdev)
		return 0;

	hstream = fe->substream->runtime->private_data;
	if (!hstream)
		return 0;

	lpib = snd_sof_dsp_read(g_ctx.sdev, HDA_DSP_HDA_BAR,
				SOF_STREAM_SD_OFFSET(hstream) +
				SOF_HDA_ADSP_REG_SD_LPIB);

	/* 环形缓冲回绕：LPIB 变小说明跨过了一圈 */
	if (fe->last_valid && lpib < fe->last_lpib)
		fe->acc_bytes += fe->ring_bytes;
	fe->last_lpib = lpib;
	fe->last_valid = true;

	return fe->acc_bytes + lpib;
}

/*
 * 数据链全环快照：把"host 环内容 → 固件 position mailbox（host_posn /
 * dai_posn / comp_posn）→ 固件 PGA 音量"一次读全。
 *   ring 全零           ⇒ IOAudio→内存 断（clip/映射层）
 *   host_posn 不推进    ⇒ 固件没在消费 host 网关（网关/管道断）
 *   dai_posn 不推进     ⇒ 固件 pipeline→SSP 断（PGA 静音/DAI 断）
 *   全部推进但无声      ⇒ 断点在 codec/功放/物理层（另行排查）
 * ⚠️ 空指针/野指针风险：fe/substream/runtime/dma_buf/area 逐层判空；
 *   mailbox read 走 sdev->bar 映射，posn_offset 已由核心校验对齐。
 */
void port_asoc_pipeline_snapshot(char *buf, size_t size)
{
	struct port_asoc_fe *fe;
	struct snd_dma_buffer *dmab;
	struct hdac_stream *hstream;
	struct sof_ipc_stream_posn posn;
	uint32_t r0 = 0, r1 = 0, r2 = 0, r3 = 0;
	uint32_t c0 = 0, c1 = 0, c2 = 0, c3 = 0;
	unsigned int pga = 0;
	int pga_ret = -1;
	int have_posn = 0;
	int c_ok = 0;

	if (!buf || !size)
		return;
	buf[0] = '\0';

	fe = &g_asoc_fe[SNDRV_PCM_STREAM_PLAYBACK];
	if (!fe->running || !fe->substream || !fe->substream->runtime)
		return;

	dmab = snd_pcm_get_dma_buf(fe->substream);
	if (dmab && dmab->area && dmab->bytes >= 64) {
		/*
		 * 采样点取 LPIB 读取窗口（硬件此刻正在播的位置附近）：
		 *   r0=lpib-256B r1=lpib r2=lpib+256B r3=lpib+512B（模环）
		 * 连续快照对比：窗口内容随时间变化 = DMA 读到推进的新数据；
		 * 窗口内容不变 = DMA 反复读同一段（回读循环实锤）。
		 * 此前固定 4 点（0/1/4/2/3 处）在回读循环下恰好可能采到
		 * 非零旧数据，掩盖"循环"本质。
		 * ⚠️ 空指针风险：lpib 偏移按环字节数取模钳制。
		 */
		uint32_t *ring = (uint32_t *)dmab->area;
		size_t nwords = dmab->bytes / 4;
		struct hdac_stream *hs =
			fe->substream->runtime->private_data;
		uint32_t lpib_bytes = 0;

		if (hs)
			lpib_bytes = snd_sof_dsp_read(g_ctx.sdev,
						      HDA_DSP_HDA_BAR,
						      SOF_STREAM_SD_OFFSET(hs) +
						      SOF_HDA_ADSP_REG_SD_LPIB);

		{
			size_t base = (lpib_bytes / 4) % nwords;
			size_t off2 = 64 % nwords;	/* 256B = 64 words */

			r0 = ring[(base + nwords - off2) % nwords];
			r1 = ring[base];
			r2 = ring[(base + off2) % nwords];
			r3 = ring[(base + 2 * off2) % nwords];
		}
	}

	hstream = fe->substream->runtime->private_data;
	if (g_ctx.sdev) {
		/*
		 * 播放流的 stream-position mailbox 绝对偏移。取自运行日志
		 * "pcm: stream dir 0, posn mailbox offset is 790984"
		 * （stream_box.offset + 固件 reply 的 posn_offset；同固件
		 * 同拓扑下每次启动相同）。若拓扑/固件变更，从日志取新值。
		 */
		memset(&posn, 0, sizeof(posn));
		snd_sof_dsp_mailbox_read(g_ctx.sdev, 790984, &posn, sizeof(posn));
		have_posn = 1;
		(void)hstream;
	}

	{
		int ret = port_mixer_get_percent("PGA1.0 1 Master Playback Volume", &pga);

		if (ret < 0)
			pga_ret = ret;
		else
			pga_ret = 0;
	}

	/* capture 环采样：DMIC gateway 是否在往环里写（4 点快照） */
	{
		struct port_asoc_fe *cfe = &g_asoc_fe[SNDRV_PCM_STREAM_CAPTURE];
		struct snd_dma_buffer *cdmab = NULL;

		if (cfe->running && cfe->substream)
			cdmab = snd_pcm_get_dma_buf(cfe->substream);
		if (cdmab && cdmab->area && cdmab->bytes >= 64) {
			uint32_t *cring = (uint32_t *)cdmab->area;
			size_t cw = cdmab->bytes / 4;

			c0 = cring[0];
			c1 = cring[cw / 4];
			c2 = cring[cw / 2];
			c3 = cring[(cw * 3) / 4];
			c_ok = 1;
		}
	}

	/*
	 * mix live 摘要（clip 最近一块）：与 ring 4 采样点同一时刻读出，
	 * 直接对比 "CoreAudio 送的" 与 "DMA 环里的"：
	 *   cfirst=%u cnum=%u（clip 块位置/大小，环内相对）
	 *   cmn/cmx（块内 float 振幅，x32768）cnz%（非零样本占比）
	 *   → cmn/cmx 有波形而 ring 4 点全 0 = clip 写环断（sampleBuf≠DMA 环）
	 * ⚠️ 空指针风险：g_clip_live_* 是纯标量（clip 初始化后才有意义，
	 *   0 值表示尚未跑过）。
	 */
	{
		extern volatile UInt32 g_clip_live_first, g_clip_live_num;
		extern volatile int g_clip_live_mn, g_clip_live_mx;
		extern volatile unsigned g_clip_live_nz;

		if (!have_posn) {
			snprintf(buf, size,
				 "ring=[%08x %08x %08x %08x]%s "
				 "cring=[%08x %08x %08x %08x] "
				 "fw-posn: none pga=%u(ret=%d) "
				 "cfirst=%u cnum=%u cmn=%d cmx=%d cnz=%u%%",
				 r0, r1, r2, r3, c_ok ? "" : "(-)",
				 c0, c1, c2, c3, pga, pga_ret,
				 g_clip_live_first, g_clip_live_num,
				 g_clip_live_mn, g_clip_live_mx,
				 g_clip_live_nz);
			return;
		}

		snprintf(buf, size,
			 "ring=[%08x %08x %08x %08x]%s "
			 "cring=[%08x %08x %08x %08x] "
			 "fw: host=%llu dai=%llu comp=%llu pga=%u(ret=%d) "
			 "cfirst=%u cnum=%u cmn=%d cmx=%d cnz=%u%%",
			 r0, r1, r2, r3, c_ok ? "" : "(-)",
			 c0, c1, c2, c3, posn.host_posn, posn.dai_posn,
			 posn.comp_posn, pga, pga_ret,
			 g_clip_live_first, g_clip_live_num,
			 g_clip_live_mn, g_clip_live_mx,
			 g_clip_live_nz);
	}
}


/*
 * 固件日志提取（IPC3 debug box）：SOF 固件把 console log 以纯文本行写在
 * SRAM debug box（SRAM_WINDOW_OFFSET(id)+elem->offset）里，行内含时间戳与
 * 模块名，不需要 .ldc 符号表就能读出关键错误（pipeline/DAI/copy 失败等）。
 * 这里扫描该区域，保留最后 N 行 ASCII（>=6 可打印字符），由
 * port_fw_log_tick() 周期刷新并经 IORegistry 属性 SOF-FwLog 发布。
 * ⚠️ 空指针/野指针风险：sdev/bar/offset 判空；读取范围钳制在 0x80000..
 * 0x100000（BAR4 共 1MB），越界直接不读。
 */
#define PORT_FWLOG_LINES 48

static char g_fwlog_buf[4096];
static unsigned int g_fwlog_seq;
static unsigned int g_fwlog_ticks;

static void port_fw_log_dump(char *buf, size_t size)
{
	struct snd_sof_dev *sdev = g_ctx.sdev;
	volatile uint8_t *base;
	uint32_t win_base, win_sz, i;
	uint32_t ls[PORT_FWLOG_LINES], ll[PORT_FWLOG_LINES];
	unsigned int lc = 0, next = 0, k;
	uint32_t run_start = 0, run_len = 0;
	size_t used = 0;
	int n;

	if (!buf || !size)
		return;
	buf[0] = '\0';

	if (!sdev || !sdev->bar[HDA_DSP_BAR])
		return;

	/* debug box 没有就退化为扫整个 SRAM 高区（0x80000..0x100000） */
	win_base = sdev->debug_box.size ? sdev->debug_box.offset : 0x80000;
	win_sz = sdev->debug_box.size ? sdev->debug_box.size : 0x80000;
	if (win_base < 0x80000 || win_base + win_sz > 0x100000) {
		win_base = 0x80000;
		win_sz = 0x80000;
	}

	base = (volatile uint8_t *)sdev->bar[HDA_DSP_BAR];

	for (i = 0; i < win_sz; i++) {
		uint8_t c = base[win_base + i];

		if (c >= 0x20 && c < 0x7f) {
			if (!run_len)
				run_start = i;
			run_len++;
			continue;
		}
		if (run_len >= 6) {
			ls[next] = run_start;
			ll[next] = run_len;
			next = (next + 1) % PORT_FWLOG_LINES;
			if (lc < PORT_FWLOG_LINES)
				lc++;
		}
		run_len = 0;
	}
	if (run_len >= 6) {
		ls[next] = run_start;
		ll[next] = run_len;
		next = (next + 1) % PORT_FWLOG_LINES;
		if (lc < PORT_FWLOG_LINES)
			lc++;
	}

	n = snprintf(buf, size, "dbgbox off=0x%x size=0x%x lines=%u\n",
		     win_base, win_sz, lc);
	if (n < 0)
		return;
	used = (size_t)n;

	for (k = 0; k < lc && used + 160 < size; k++) {
		unsigned int idx = (next + PORT_FWLOG_LINES - lc + k) %
				   PORT_FWLOG_LINES;
		uint32_t s = ls[idx], l = ll[idx];
		uint32_t j;

		n = snprintf(buf + used, size - used, "[%06x] ",
			     win_base + s);
		if (n < 0 || (size_t)n >= size - used)
			break;
		used += (size_t)n;
		for (j = 0; j < l && used + 1 < size; j++) {
			uint8_t c = base[win_base + s + j];

			buf[used++] = (char)c;
		}
		buf[used++] = '\n';
	}
	buf[used < size ? used : size - 1] = '\0';
}

/* publishPosition 每 10ms 调一次；每 50 次（~0.5s）刷一次固件日志 */
unsigned int port_fw_log_tick(void)
{
	if (++g_fwlog_ticks >= 50) {
		g_fwlog_ticks = 0;
		port_fw_log_dump(g_fwlog_buf, sizeof(g_fwlog_buf));
		return ++g_fwlog_seq;
	}
	return g_fwlog_seq;
}

const char *port_fw_log_text(void)
{
	return g_fwlog_buf;
}

/*
 * IPC3 debug box 原始内容 hex dump（SOF-FwBox）：SOF 的 log 环是二进制
 * 条目 + 字符串表在 .ldc，纯文本扫描读不到；把原始字节拉出来配合
 * sof-bin 的 .ldc 离线解码（sof-logger 格式），才能看到固件侧报错。
 * ⚠️ 空指针/野指针风险：sdev/bar 判空；读取范围钳制 ≤4KB。
 */
void port_fw_debugbox_hex(char *buf, size_t size)
{
	struct snd_sof_dev *sdev = g_ctx.sdev;
	volatile uint8_t *base;
	uint32_t off, sz, i;

	if (!buf || !size)
		return;
	buf[0] = '\0';

	if (!sdev || !sdev->bar[HDA_DSP_BAR])
		return;

	off = sdev->debug_box.offset;
	sz = sdev->debug_box.size;
	if (off < 0x80000 || off + sz > 0x100000 || sz == 0) {
		snprintf(buf, size, "dbgbox invalid off=0x%x size=0x%x",
			 off, sz);
		return;
	}
	if (sz > 0x1000)
		sz = 0x1000;

	base = (volatile uint8_t *)sdev->bar[HDA_DSP_BAR];

	{
		size_t used = 0;
		int n;

		n = snprintf(buf, size, "dbgbox off=0x%x size=%u\n", off, sz);
		if (n < 0)
			return;
		used = (size_t)n;

		for (i = 0; i < sz && used + 80 < size; i += 16) {
			uint32_t j;

			n = snprintf(buf + used, size - used, "%06x:",
				     off + i);
			if (n < 0 || (size_t)n >= size - used)
				break;
			used += (size_t)n;
			for (j = 0; j < 16 && i + j < sz; j++) {
				n = snprintf(buf + used, size - used, " %02x",
					     base[off + i + j]);
				if (n < 0 || (size_t)n >= size - used)
					break;
				used += (size_t)n;
			}
			buf[used++] = '\n';
		}
		buf[used < size ? used : size - 1] = '\0';
	}
}

int port_asoc_pcm_state(int dir, uint32_t *lpib, uint32_t *ctl, uint32_t *tag,
			uint32_t *format, uint64_t *fw_pos, uint64_t *dai_posn,
			uint32_t *dpib)
{
	struct port_asoc_fe *fe;
	struct hdac_stream *hstream;
	uint32_t sd;

	if (dir != SNDRV_PCM_STREAM_PLAYBACK && dir != SNDRV_PCM_STREAM_CAPTURE)
		return -EINVAL;

	fe = &g_asoc_fe[dir];
	if (!fe->running || !fe->substream || !fe->substream->runtime ||
	    !g_ctx.sdev)
		return -ENODEV;

	hstream = fe->substream->runtime->private_data;
	if (!hstream)
		return -ENODEV;

	sd = SOF_STREAM_SD_OFFSET(hstream);
	if (lpib)
		*lpib = snd_sof_dsp_read(g_ctx.sdev, HDA_DSP_HDA_BAR,
					 sd + SOF_HDA_ADSP_REG_SD_LPIB);
	if (ctl)
		*ctl = snd_sof_dsp_read(g_ctx.sdev, HDA_DSP_HDA_BAR,
					sd + SOF_HDA_ADSP_REG_SD_CTL);
	if (tag)
		*tag = hstream->stream_tag;
	if (format)
		*format = hstream->format_val;

	/*
	 * DPIB（DSP 侧维护的数据位置，上游 cAVS 默认用它做位置指针）：
	 * AZX_REG_VS_SDXDPIB_XBASE(0x1084) + 0x20*index，HDA bar。
	 * LPIB 走而 DPIB 不走 = DMA 引擎在搬但 FW 网关未确认消费。
	 */
	if (dpib)
		*dpib = snd_sof_dsp_read(g_ctx.sdev, HDA_DSP_HDA_BAR,
					 0x1084 + 0x20 * hstream->index);

	/*
	 * 固件侧侦测点（一次读全，定位数据面断点）：
	 *   host_posn = 固件网关消费的位置（LPIB 走但它不走=网关断）
	 *   dai_posn  = 固件 DAI（SSP0）处理的位置（host 走它不走=pipeline→DAI 断；
	 *               它走 = SSP0 在发，断点在 codec I2S 接收/模拟链）
	 */
	if (fw_pos || dai_posn) {
		struct sof_ipc_stream_posn posn;
		struct sof_intel_hda_stream *hda_stream =
			container_of(hstream, struct sof_intel_hda_stream,
				     hext_stream.hstream);

		if (fw_pos)
			*fw_pos = 0;
		if (dai_posn)
			*dai_posn = 0;
		if (hda_stream->sof_intel_stream.posn_offset) {
			(void)sof_mailbox_read(g_ctx.sdev,
					       hda_stream->sof_intel_stream.posn_offset,
					       &posn, sizeof(posn));
			if (fw_pos)
				*fw_pos = posn.host_posn;
			if (dai_posn)
				*dai_posn = posn.dai_posn;
		}
	}

	return 0;
}

/*
 * 下段通路自测音源（220Hz 正弦，-8dB，20 秒）。
 *
 * 数据路径（不经过 IOAudioFamily/CoreAudio）：
 *   本函数每 10ms 被调用一次（publishPosition 的 timer），向 FE 播放环
 *   （snd_dma_buffer.area）写入 480 帧 S24_LE 立体声正弦；写入位置取
 *   当前 LPIB 读指针 + 2 个 period 提前量，保证 DMA 到达前数据已就位。
 *
 * 音源：16 点正弦表，Q16 相位累加，220Hz @48kHz，振幅 0.4（-8dB）。
 *
 * ⚠️ 空指针/野指针风险：fe/substream/runtime/dma_buf/area 逐层判空；
 *   ring_bytes 非零才取模；测试只读 LPIB、不触碰硬件寄存器。
 */

/* 16 点正弦表（满幅 0.4 × 8388607 ≈ 3355443 缩放后的 S24_LE 值） */
/*
 * Publish the mailbox layout parsed by the ported core.  The IOAudio-facing
 * pipeline IPC runs on the work loop and polls replies directly, so it needs
 * the same downstream mailbox offset the ported core negotiated with FW.
 */
int port_sof_mailbox(u32 *host_off, u32 *host_size, u32 *dsp_off, u32 *dsp_size)
{
	struct snd_sof_dev *sdev = port_cur_sdev();

	if (!sdev)
		return -ENODEV;

	if (host_off)
		*host_off = sdev->host_box.offset;
	if (host_size)
		*host_size = sdev->host_box.size;
	if (dsp_off)
		*dsp_off = sdev->dsp_box.offset;
	if (dsp_size)
		*dsp_size = sdev->dsp_box.size;
	return 0;
}

void port_irq_unbind(void);

void port_sof_teardown(void)
{
	struct port_sof_ctx *c = &g_ctx;

	if (c->sdev) {
		/*
		 * A boot that failed part-way leaves a half initialised sdev;
		 * hda_dsp_remove() would dereference state that does not exist
		 * yet.  Only a fully booted device gets the full teardown.
		 */
		if (c->booted) {
			hda_dsp_remove(c->sdev);
			hda_dsp_remove_late(c->sdev);
		}
		port_kfree(c->sdev);
		c->sdev = NULL;
	}
	c->booted = 0;

	/* release any mapping left behind by a partial hda_dsp_probe() */
	port_pci_iounmap_all();

	/* the IRQ callbacks must not outlive the device they dispatch into */
	port_irq_unbind();
}

/* IPC3 ops tables whose real definitions live in the ASoC-dependent files
 * (ipc3-pcm.c / ipc3-topology.c).  The audio data path is owned by IOAudio,
 * so PCM and topology IPC handlers are inert here. */
/*
 * snd_sof_ipc_init() rejects an IPC provider unless these mandatory ops are
 * non-NULL.  Topology/control/tracing are handled by IOAudio, so the bodies
 * are inert, but the pointers must exist for the IPC core to initialize.
 */
static const struct sof_ipc_tplg_widget_ops port_tplg_widget_ops = { 0 };
static const struct sof_ipc_tplg_control_ops port_tplg_control_ops = { 0 };

/* ipc3_dtrace_ops / ipc3_dtrace_posn_update 由 alsa/ipc3-dtrace.c 原生提供
 * （2026-12-20 已进编译；此前空桩使固件 trace 全程 inert）。 */
/*
 * SOF-FwTrace 发布包装：把 DMA-trace 环（主机 DRAM）交给 IORegistry 周期发布。
 * sdev 来源 = g_ctx.sdev（boot 成功后非空）；未 boot 时返回 -ENODEV。
 * ⚠️ 空指针风险：全链判空，不引入野指针。
 */
/* 定义在 alsa/ipc3-dtrace.c（同为 C 文件，链接一致） */
int ipc3_dtrace_diag_dump(struct snd_sof_dev *sdev, u32 chunk, char *buf,
			  size_t size);

/* chunk 循环发布全环：每 50 tick 发一块，8 块一轮（64KB）。
 * 头部追加 trace 流的 LPIB 作为"固件 DMA 心跳"：LPIB 持续增长 = 固件
 * HDA DMA 活着；冻结 = 固件 DMA/调度死亡（2026-12-20 实测出现过：
 * trace 在拓扑恢复中段死亡后 host_off 永久冻结）。
 * ⚠️ 空指针风险：hw_pdata/dtrace_stream 均判空，无流时不输出该字段。 */
/*
 * 固件全局日志级别（上游 TRACE_FILTER_UPDATE IPC 的 port 包装；
 * debugfs 在本移植不可用）。诊断 host copier/管线 copy 内部行为时
 * 把级别开到 4（DEBUG），DMA-trace 环即包含 comp_dbg 日志。
 * ⚠️ 空指针风险：g_ctx.sdev 未 boot 时返回 -ENODEV，不空解引用。
 */
int port_fw_trace_debug_level(int level)
{
	struct snd_sof_dev *sdev = g_ctx.sdev;

	if (!sdev)
		return -ENODEV;

	/* 定义在 alsa/ipc3-dtrace.c（同为 C 文件，链接一致） */
	extern int ipc3_trace_filter_set_global_level(struct snd_sof_dev *sdev,
						      int level);

	return ipc3_trace_filter_set_global_level(sdev, level);
}

/*
 * PPCTL 处理管道使能（上游 hda_resume 路径的等价物）。
 * ⚠️ 2026-12-26 数据面全断的根因：GPROCEN(BIT30) 是 DSP 介入 HDA DMA
 * 的总开关（decoupled 模式）。Linux 上由 pm_runtime 框架在每次
 * resume 时经 hda_dsp_resume→ppcap_enable 重新使能；本移植没有
 * PM 框架，fw boot 流程的控制器 reset（hda_dsp_ctrl_init_chip 的
 * link reset）清掉 probe 时置的位后永远没人重开 → SDn 处于耦合
 * 模式，数据不进 DSP 视野：host copier 无数据可搬（fw_pos=0）、
 * 双向无声、零 ERROR（与全部实测吻合：LPIB 在动=硬件搬运活着，
 * IPC/管线/调度全绿）。
 * ⚠️ 空指针风险：g_ctx.sdev 判空；幂等（update_bits）可重复调用。
 */
int port_hda_ppcap_enable(bool enable)
{
	struct snd_sof_dev *sdev = g_ctx.sdev;
	u32 val;

	if (!sdev)
		return -ENODEV;

	if (!sdev->bar[HDA_DSP_PP_BAR])
		return -ENXIO;

	val = enable ? (SOF_HDA_PPCTL_GPROCEN | SOF_HDA_PPCTL_PIE) : 0;

	snd_sof_dsp_update_bits(sdev, HDA_DSP_PP_BAR, SOF_HDA_REG_PP_PPCTL,
				SOF_HDA_PPCTL_GPROCEN | SOF_HDA_PPCTL_PIE,
				val);
	return 0;
}

/*
 * PPCTL 实时读数（GPROCEN/PIE 的保持性验证）：驱动写入后若被运行期
 * 流程（控制器 reset/DSP power 事件）再次清零，SOF-Pos 曲线直接可见。
 * ⚠️ 空指针风险：g_ctx.sdev 与 PP BAR 判空，异常返回 0。
 */
uint32_t port_asoc_ppctl_read(void)
{
	struct snd_sof_dev *sdev = g_ctx.sdev;

	if (!sdev || !sdev->bar[HDA_DSP_PP_BAR])
		return 0;

	return snd_sof_dsp_read(sdev, HDA_DSP_PP_BAR, SOF_HDA_REG_PP_PPCTL);
}

/*
 * IPC PCM_PARAMS 关键字段的并发安全发布（Linux 上这些值在 ftrace 可见）。
 * 走独立结构而非 g_log_lines 环形——环形计数器无锁，start 线程与
 * publishPosition 定时线程并发写会丢条目（实测日志缺失）。
 * 读取端返回 0 表示尚无数据。
 * ⚠️ 空指针风险：buf 判空；字段为纯标量快照，读写竞态最多读到旧值。
 */
static struct {
	u32 comp_id;
	u32 ptbl_addr;
	u32 buf_size;
	u32 stream_tag;
	u32 period_bytes;
	u32 direction;
	bool valid;
} g_ipc_params_diag;

/*
 * spcm_bind 诊断快照（Linux 上等价信息在 debugfs topology 里）：
 * caps 名 + 匹配到的 widget（名/sname/dapm id/comp_id）+ 方向。
 * comp_id=0 悬案的关键对照：IPC PCM_PARAMS 的 comp_id 必须指向
 * host copier（aif_in widget），若 find_swidget_sname 匹配错了
 * widget（或 caps 名解析为空），数据面全断且零 ERROR。
 * ⚠️ 空指针风险：三个字符串参数都判空后拷贝；快照纯标量读写。
 */
static struct {
	char caps[48];
	char wname[48];
	char wsname[48];
	u32 wid;
	u32 comp_id;
	int dir;
	bool valid;
} g_bind_diag[2];

void port_bind_diag(int direction, const char *caps_name, const char *w_name,
		    const char *w_sname, u32 w_id, u32 comp_id)
{
	int i;

	if (direction != 0 && direction != 1)
		return;
	i = direction;
	g_bind_diag[i].caps[0] = 0;
	g_bind_diag[i].wname[0] = 0;
	g_bind_diag[i].wsname[0] = 0;
	if (caps_name)
		snprintf(g_bind_diag[i].caps, sizeof(g_bind_diag[i].caps),
			 "%s", caps_name);
	if (w_name)
		snprintf(g_bind_diag[i].wname, sizeof(g_bind_diag[i].wname),
			 "%s", w_name);
	if (w_sname)
		snprintf(g_bind_diag[i].wsname, sizeof(g_bind_diag[i].wsname),
			 "%s", w_sname);
	g_bind_diag[i].wid = w_id;
	g_bind_diag[i].comp_id = comp_id;
	g_bind_diag[i].dir = direction;
	g_bind_diag[i].valid = true;
}

int port_bind_diag_text(char *buf, size_t size)
{
	int off = 0, i;

	if (!buf || !size)
		return -EINVAL;
	buf[0] = 0;
	for (i = 0; i < 2; i++) {
		int n;

		if (!g_bind_diag[i].valid)
			continue;
		n = snprintf(buf + off, size - off,
			     "%sdir=%d caps='%s' widget='%s' sname='%s' id=%u comp_id=%u",
			     off ? " | " : "", g_bind_diag[i].dir,
			     g_bind_diag[i].caps, g_bind_diag[i].wname,
			     g_bind_diag[i].wsname, g_bind_diag[i].wid,
			     g_bind_diag[i].comp_id);
		if (n < 0 || (size_t)n >= size - off)
			break;
		off += n;
	}
	return off ? 0 : -ENODEV;
}

void port_ipc_params_diag(u32 comp_id, u32 ptbl_addr, u32 buf_size,
			  u32 stream_tag, u32 period_bytes, u32 direction)
{
	g_ipc_params_diag.comp_id = comp_id;
	g_ipc_params_diag.ptbl_addr = ptbl_addr;
	g_ipc_params_diag.buf_size = buf_size;
	g_ipc_params_diag.stream_tag = stream_tag;
	g_ipc_params_diag.period_bytes = period_bytes;
	g_ipc_params_diag.direction = direction;
	g_ipc_params_diag.valid = true;
}

int port_ipc_params_diag_text(char *buf, size_t size)
{
	if (!buf || !size)
		return -EINVAL;
	if (!g_ipc_params_diag.valid)
		return -ENODEV;

	snprintf(buf, size,
		 "dir=%u comp_id=%u ptbl=0x%08x buf=%u tag=%u period=%u",
		 g_ipc_params_diag.direction, g_ipc_params_diag.comp_id,
		 g_ipc_params_diag.ptbl_addr, g_ipc_params_diag.buf_size,
		 g_ipc_params_diag.stream_tag, g_ipc_params_diag.period_bytes);
	return 0;
}

int port_fw_trace_dump(u32 chunk, char *buf, size_t size)
{
	struct snd_sof_dev *sdev = g_ctx.sdev;
	struct sof_intel_hda_dev *hda;
	int n = 0;

	if (!sdev)
		return -ENODEV;
	n = ipc3_dtrace_diag_dump(sdev, chunk, buf, size);
	if (n < 0)
		return n;

	hda = sdev->pdata ? (struct sof_intel_hda_dev *)sdev->pdata->hw_pdata
			  : NULL;
	if (hda && hda->dtrace_stream &&
	    hda->dtrace_stream->hstream.stream_tag) {
		struct hdac_stream *hs = &hda->dtrace_stream->hstream;
		uint32_t lpib = snd_sof_dsp_read(sdev, HDA_DSP_HDA_BAR,
						 SOF_STREAM_SD_OFFSET(hs) +
						 SOF_HDA_ADSP_REG_SD_LPIB);

		snprintf(buf + strlen(buf), size - strlen(buf),
			 "trace_sd=%d lpib=%u\n", hs->index, lpib);
	}
	return n;
}
