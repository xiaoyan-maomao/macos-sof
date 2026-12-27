/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * sof_audio.cpp - IOAudioFamily glue: one engine with a playback and a
 * capture stream, both backed by DSP host DMA rings.
 *
 * This file is Core Audio integration only.  Every hardware decision is made
 * by the ported Linux SOF/ASoC core (src/port): bring-up, firmware, machine
 * selection, codec configuration and the PCM data plane all follow the
 * upstream code paths.  The glue:
 *
 *   - allocates the physically contiguous DMA rings the DSP's 32-bit page
 *     tables require (IOKit, see sof_iokit.cpp),
 *   - owns the interrupt event source and hands it to the ported core once
 *     the core registered its threaded handlers,
 *   - runs the Linux front-end PCM sequence (open -> hw_params -> prepare ->
 *     trigger) through the port_asoc_pcm_* bridge on engine start/stop,
 *   - maps IOAudio volume/mute changes onto the ASoC card's own kcontrols
 *     ("Master Playback Volume" / "PCM 0 Capture Volume") through the
 *     port_mixer_* bridge -- the codec itself is configured exclusively by
 *     the ported upstream ASoC codec driver.
 *
 * The kext builds Apple's IOAudioFamily sources into itself (see src/ioa), so
 * the driver registers its own IOAudioDevice/IOAudioEngine subclasses and can
 * be injected through OpenCore into the boot kernel collection without
 * depending on IOAudioFamily from the system kernel collection.
 */

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOFilterInterruptEventSource.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/audio/IOAudioDevice.h>
#include <IOKit/audio/IOAudioEngine.h>
#include <IOKit/audio/IOAudioStream.h>
#include <IOKit/audio/IOAudioPort.h>
#include <IOKit/audio/IOAudioLevelControl.h>
#include <IOKit/audio/IOAudioToggleControl.h>
#include <IOKit/audio/IOAudioSelectorControl.h>
#include <libkern/c++/OSString.h>
#include <libkern/c++/OSData.h>

#include <sofhost/port_host.h>
extern "C" int port_sof_boot(void *pci_dev, void *workloop, void *owner, void *irq);
extern "C" int port_irq_port_owned(void);
extern "C" int port_irq_filter_dispatch(void);
extern "C" void port_irq_thread_dispatch(void);
extern "C" void port_irq_stats(unsigned long *filters, unsigned long *threads);
extern "C" const char *port_log_history(void);
extern "C" const char *port_log_entry(unsigned int idx);
extern "C" int port_sof_fw_state(void);
extern "C" void port_sof_teardown(void);
extern "C" int port_boot_step;

/* FE PCM direction indices, matching SNDRV_PCM_STREAM_PLAYBACK/CAPTURE */
#define SOF_STREAM_PLAYBACK	0
#define SOF_STREAM_CAPTURE	1

/*
 * IOAudio 数据面与 Linux ASoC FE PCM 的桥：start 走 Linux 的
 * open -> hw_params -> prepare -> trigger(START)，缓冲区就是本引擎的 DMA 环。
 */
extern "C" int port_asoc_pcm_start(int direction, unsigned int rate,
				   unsigned int channels, unsigned int valid_bits,
				   unsigned int container_bits, void *vaddr,
				   uint64_t paddr, unsigned int bytes,
				   unsigned int period_bytes);
extern "C" int port_asoc_pcm_stop(int direction);
/* 关机/卸载时的“只动寄存器、不发 IPC”的停止路径 */
extern "C" int port_asoc_pcm_quiesce(int direction);
/*
 * PPCTL 实时读数（定义在 port_asoc_stubs.c）：验证 GPROCEN/PIE 的
 * 保持性——start 时写入后若被运行期流程清零，SOF-Pos 曲线直接可见。
 */
extern "C" uint32_t port_asoc_ppctl_read(void);
/*
 * 固件全局日志级别开关（上游 TRACE_FILTER_UPDATE 的 port 包装，
 * 定义在 port_asoc_stubs.c）：引擎 start 时开到 DEBUG(4)，让
 * host copier / pipeline copy 的 comp_dbg 日志进入 DMA-trace 环，
 * 用于定位"host copier 不搬运"的数据面断点。
 */
extern "C" int port_fw_trace_debug_level(int level);
/*
 * PPCTL 处理管道使能（定义在 port_asoc_stubs.c）：GPROCEN 是 DSP
 * 介入 HDA DMA 的总开关，本移植无 PM 框架、fw boot 的控制器 reset
 * 会清掉它且无人重开 → 每次引擎 start 显式重使能（幂等）。
 */
extern "C" int port_hda_ppcap_enable(bool enable);
/*
 * IPC PCM_PARAMS 快照读取（定义在 port_asoc_stubs.c）：并发安全通道
 * （g_log_lines 环形有丢写竞态）。comp_id 必须等于 host copier 组件
 * id、ptbl 必须 < 4G（SDn 32 位），任一不满足即解释数据面全断。
 */
extern "C" int port_ipc_params_diag_text(char *buf, size_t size);
/*
 * IOAudio 用户客户端 IO 统计（定义在 IOAudioEngineUserClient.cpp）：
 * performClientIO 总/输入/输出调用数 + 客户端缓冲注册计数——判断
 * HAL 是否在做输出方向 IO（clip 不走时看是 HAL 没调还是驱动内部断）。
 */
extern "C" void ioa_uc_io_stats(unsigned int *total, unsigned int *in,
				 unsigned int *out, unsigned int *reg_out,
				 unsigned int *reg_in, unsigned int *reg_err);
extern "C" int ioa_uc_io_dbg_text(char *buf, unsigned int size);
/*
 * spcm_bind 诊断读取（定义在 port_asoc_stubs.c）：caps 名 + 绑定的
 * widget 身份 + comp_id——验证 IPC 寻址是否指向 host copier。
 */
extern "C" int port_bind_diag_text(char *buf, size_t size);
/*
 * 引擎环几何下限（alsa/pcm.c 的 sof_pcm_open 用）：拓扑声明的
 * buffer_size_max（PCM1C = 64KiB）小于 IOAudio 几何不变量要求的输入环
 * 128KiB，open 时须把 hw 约束抬到这个下限，否则采集 hw_params
 * refine -EINVAL（2026-12-26 实测 -22）。宏定义在下方 defines 区，
 * 实现在 createStreams 之后（见文件后段的同名函数）。
 */
extern "C" unsigned int port_ioa_min_ring_bytes(int direction);
extern "C" uint64_t port_asoc_pcm_position(int direction);
extern "C" void port_asoc_pipeline_snapshot(char *buf, size_t size);
extern "C" void port_delayed_work_tick(void);
/* 固件日志提取（定义在 port_asoc_stubs.c，必须 C 链接） */
extern "C" unsigned int port_fw_log_tick(void);
extern "C" const char *port_fw_log_text(void);
extern "C" void port_fw_debugbox_hex(char *buf, size_t size);
extern "C" int port_fw_trace_dump(unsigned int chunk, char *buf, size_t size);
extern "C" unsigned int port_es8336_amp_raw(void);
extern unsigned int g_be_hw_count, g_be_trig_count;
extern int g_trig_reply_error, g_trig_reply_comp, g_trig_reply_cmd,
	g_trig_transport_ret;
extern "C" int port_asoc_pcm_state(int direction, uint32_t *lpib, uint32_t *ctl,
				   uint32_t *tag, uint32_t *format,
				   uint64_t *fw_pos, uint64_t *dai_posn,
				   uint32_t *dpib);
extern "C" void port_asoc_pcm_debug(int direction);

/* every hardware interrupt entry, kept for the failure diagnostics property */
static unsigned long g_irq_seen;
static unsigned long g_clip_calls;
static bool s_clip_probed;		/* 播放 mixBuf 探针（每引擎一次） */
static bool s_capture_probed;	/* 采集环探针（独立，避免抢占） */
/* 强符号标记：验证探针代码块真实进入编译产物（防后端优化消除的争议） */
const char g_sof_clip_probe_marker[] = "SOF-CLIP-PROBE-MARKER";
static unsigned long g_conv_calls;
volatile UInt32 g_clip_live_first, g_clip_live_num;
volatile int g_clip_live_mn, g_clip_live_mx;
volatile unsigned g_clip_live_nz;
/* 采集内容探针（convertInputSamples 源环采样，同 clip 探针法） */
volatile UInt32 g_conv_live_first, g_conv_live_num;
volatile int g_conv_live_mn, g_conv_live_mx;
volatile unsigned g_conv_live_nz;
/* 分通道统计（s16 量纲 min/max 与非零占比%）：定位 Dmic0 哪几路有真实麦克风信号 */
volatile int g_conv_live_cmn[4] = {0,0,0,0};
volatile int g_conv_live_cmx[4] = {0,0,0,0};
volatile unsigned g_conv_live_cnz[4] = {0,0,0,0};

static unsigned long g_pos_ticks;
static long g_out_lpib_rate;	/* 播放 LPIB 速率 B/s（10ms tick 差分） */
static long g_in_lpib_rate;	/* 采集 LPIB 速率 B/s */
extern "C" unsigned long port_dma_fail_size;
extern "C" unsigned long port_dma_fail_code;

#define SOF_RING_BYTES		65536	/* host DMA ring：64KB=170ms@48k，给 CoreAudio 对齐留足余量（16KB=42.7ms 时写读竞争临界）*/
/*
 * 引擎几何不变量（IOAudioFamily 架构假设，2026-12-26 panic 三连的根因）：
 * numSampleFramesPerBuffer 是"全引擎一个值"，performClientIO 的入口校验
 * （firstSampleFrame < numSampleFramesPerBuffer）对输入/输出一视同仁。
 * 输出/输入环必须容纳同样的帧数，否则播放启动后输入 IO 会拿到
 * 播放环位置（最大 8191）去索引小几何的采集环 —— 读越界 + 客户端
 * 缓冲写越界（233745 coreaudiod 写越界 4.6KB；235153 mobileassetd /
 * 235732 audiomxd 崩在 entitlements 解析 = 被静默写坏的受害者）。
 *   引擎帧数 = SOF_RING_BYTES / (2ch × 4B) = 8192 帧（冻结，见
 *   performFormatChange —— 输出容器固定 32 位，帧长恒 8B）。
 *   输入环   = 8192 帧 × (4ch × 4B) = 128 KiB。
 */
#define SOF_ENGINE_FRAMES	(SOF_RING_BYTES / (SOF_MAX_CHANNELS * 4))
/*
 * 采集走 DMIC：tplg 的 PCM1C 固定 4 声道 / s32le。环大小按引擎几何
 * （8192 帧）而不是最小需求（2048 帧 × 16B = 32KB）分配。
 */
#define SOF_IN_RING_BYTES	(SOF_ENGINE_FRAMES * SOF_IN_CHANNELS * 4)
#define SOF_IN_CHANNELS		4
#define SOF_PERIODS		8	/* 2 KiB per period, ~10 ms at 48 kHz */
#define SOF_NUM_RATES		1	/* ES8336 runs from 19.2 MHz MCLK at 48 kHz */
#define SOF_MAX_CHANNELS	2

/*
 * Bring-up switch: the speaker path (SSP0 playback) is validated first.  The
 * capture DAI shares the SSP platform device with playback, so leaving it out
 * of the first engine start keeps the two DSP pipelines from racing over the
 * link while the playback trigger is being debugged.
 */
/*
 * 2026-12-26 11:1x：播放已用新时间戳链验证通过（outok 两万+、clip 持续增长）。
 * 采集实验开关拨回 1：采集 PCM 的 -22（拓扑 buffer_size_max 64K < 引擎
 * 几何 128K）已由 port_ioa_min_ring_bytes 修复，几何/页表就绪，启用 DMIC
 * 采集管线（PCM1C，4ch s32le）。
 */
#define SOF_ENABLE_CAPTURE	1	/* 采集开启：输出已验证通过 */

#define SOF_VOLUME_MIN_DB	(-600)	/* -60 dB in 0.1 dB units */

/*
 * ASoC kcontrols the volume/mute handlers drive.  The firmware gain is the
 * single level authority: playback gain lives in the DSP ("Master Playback
 * Volume" from the topology, applied through the upstream SOF IPC path), the
 * capture gain lives on the DMIC path ("PCM 0 Capture Volume").  Codec-local
 * controls are never touched from here -- the ported es8316 codec driver owns
 * the ES8336 end to end.
 */
/*
 * 拓扑 kcontrol 全名（实测于运行时 card->controls 普查，BEBD88CB）：
 *   播放主链 PGA1.0  -> "PGA1.0 1 Master Playback Volume"
 *   采集主链 PGA2.0  -> "PGA2.0 2 PCM 0 Capture Volume"
 * ASoC 拓扑给 kcontrol 挂 widget 名前缀（"<widget> <ctl_name>"）。
 */
#define SOF_OUT_VOL_CTL		"PGA1.0 1 Master Playback Volume"
#define SOF_IN_VOL_CTL		"Dmic0 Capture Volume"
#define SOF_DEFAULT_VOLUME	80

/*
 * Mute is modelled as "remember the level, then drive the firmware gain to
 * silence": neither the topology nor the es8316 codec driver exposes a mute
 * kcontrol, and upstream es8316 mutes through DAPM/PCM triggers instead.
 * These are the Core Audio glue's own state, not hardware state.
 */
static unsigned int g_out_vol_restore = SOF_DEFAULT_VOLUME;
static bool g_out_muted;
static unsigned int g_in_vol_restore = SOF_DEFAULT_VOLUME;
static bool g_in_muted;

class SOFAudioDevice;

/* ------------------------------------------------------------------ engine */

class SOFAudioEngine : public IOAudioEngine {
	OSDeclareDefaultStructors(SOFAudioEngine)

public:
	SOFAudioDevice		*mDevice;

	IOAudioStream		*mOutput;
	IOAudioStream		*mInput;

	/* 数据面交给 Linux ASoC 的 FE PCM（PCM0P/PCM0C）驱动 */
	bool			mOutStarted;
	bool			mInStarted;
	/* stop() 已进入系统关机/卸载流程：停止时不再等待 IPC */
	bool			mShutdown;

	sof_dma_buf_t		mOutRing;
	sof_dma_buf_t		mInRing;

	uint32_t		mRate;
	uint16_t		mBitDepth;	/* valid bits */
	uint16_t		mBitWidth;	/* container bits */
	uint16_t		mChannels;
	uint32_t		mFrameBytes;

	/* 采集（DMIC）与播放的格式不同：4ch / 32bit */
	uint16_t		mInBitDepth;
	uint16_t		mInBitWidth;
	uint16_t		mInChannels;
	uint32_t		mInFrameBytes;

	bool			initWithDevice(SOFAudioDevice *device);
	virtual void		free() override;
	virtual bool		initHardware(IOService *provider) override;

	virtual IOReturn	performFormatChange(IOAudioStream *stream,
						    const IOAudioStreamFormat *newFormat,
						    const IOAudioSampleRate *newRate) override;
	virtual IOReturn	performAudioEngineStart() override;
	virtual IOReturn	performAudioEngineStop() override;
	/*
	 * 关机/卸载兜底：coreaudiod client 未断时 IOAudioFamily 拆引擎不经过
	 * performAudioEngineStop —— 流还开着、SDn RUN 未清会让 HDA 控制器
	 * 进不了 D3 → 电源关断挂死（关机后电源键常亮）。terminate 阶段只做
	 * 寄存器级 quiesce，不做任何同步等待。
	 */
	virtual bool		willTerminate(IOService *provider,
					      IOOptionBits options) override;
	virtual UInt32		getCurrentSampleFrame() override;

	virtual IOReturn	clipOutputSamples(const void *mixBuf, void *sampleBuf,
						  UInt32 firstSampleFrame, UInt32 numSampleFrames,
						  const IOAudioStreamFormat *streamFormat,
						  IOAudioStream *audioStream) override;
	virtual IOReturn	convertInputSamples(const void *sampleBuf, void *destBuf,
						   UInt32 firstSampleFrame, UInt32 numSampleFrames,
						   const IOAudioStreamFormat *streamFormat,
						   IOAudioStream *audioStream) override;

	bool			createStreams();
	bool			createControls();
	void			refreshTimestamp();
	void			publishPosition();
	/* 寄存器级停流（不发 IPC）：关机/卸载路径由设备侧直接调用 */
	void			quiesce();

	static IOReturn		outputVolumeChanged(OSObject *target, IOAudioControl *control,
						    SInt32 oldValue, SInt32 newValue);
	static IOReturn		outputMuteChanged(OSObject *target, IOAudioControl *control,
						  SInt32 oldValue, SInt32 newValue);
	static IOReturn		inputVolumeChanged(OSObject *target, IOAudioControl *control,
						   SInt32 oldValue, SInt32 newValue);
	static IOReturn		inputMuteChanged(OSObject *target, IOAudioControl *control,
						 SInt32 oldValue, SInt32 newValue);

private:
	void			releaseStreams();
};

/* ------------------------------------------------------------------ device */

class SOFAudioDevice : public IOAudioDevice {
	OSDeclareDefaultStructors(SOFAudioDevice)

public:
	SOFAudioEngine		*mEngine;
	IOFilterInterruptEventSource *mInterrupt;
	IOTimerEventSource	*mTimer;
	bool			mTornDown;

	virtual bool		init(OSDictionary *dictionary = NULL) override;
	virtual void		free() override;
	virtual IOService	*probe(IOService *provider, SInt32 *score) override;
	virtual bool		initHardware(IOService *provider) override;
	virtual void		stop(IOService *provider) override;

	bool			setupInterrupt(IOService *provider);
	void			teardown();

	static void		interruptAction(OSObject *owner, IOInterruptEventSource *src,
						int count);
	static bool		interruptFilter(OSObject *owner, IOFilterInterruptEventSource *src);
	static void		timerAction(OSObject *owner, IOTimerEventSource *sender);

	static int		findInterruptIndex(IOService *provider, bool allowMSI);
};

OSDefineMetaClassAndStructors(SOFAudioDevice, IOAudioDevice)
OSDefineMetaClassAndStructors(SOFAudioEngine, IOAudioEngine)

/* ------------------------------------------------------------ engine impl */

bool SOFAudioEngine::initWithDevice(SOFAudioDevice *device)
{
	if (!device || !IOAudioEngine::init(NULL))
		return false;

	mDevice = device;
	mOutStarted = false;
	mInStarted = false;
	mShutdown = false;
	mRate = 48000;
	/* ES8336 on SSP0 is a 24-bit codec carried in 32-bit slots */
	mBitDepth = 24;
	mBitWidth = 32;
	mChannels = SOF_MAX_CHANNELS;
	mFrameBytes = mChannels * (mBitWidth / 8);

	/* DMIC 采集：4 声道、32 位容器 */
	mInBitDepth = 24;	/* 24 valid bits：固件/FE 协商为 SOF_IPC_FRAME_S24_4LE */
	mInBitWidth = 32;
	mInChannels = SOF_IN_CHANNELS;
	mInFrameBytes = mInChannels * (mInBitWidth / 8);

	return true;
}

void SOFAudioEngine::free()
{
	/*
	 * 引擎可能在未走 stop() 的情况下被释放（例如关机顺序变化）。
	 * 先把还在跑的 SDn 停掉，且只碰寄存器，避免释放 DMA 环后硬件仍在搬运。
	 */
	if (mOutStarted)
		(void)port_asoc_pcm_quiesce(SOF_STREAM_PLAYBACK);
	if (mInStarted)
		(void)port_asoc_pcm_quiesce(SOF_STREAM_CAPTURE);

	releaseStreams();
	sof_dma_free(&mOutRing);
	sof_dma_free(&mInRing);

	if (mOutput) {
		mOutput->release();
		mOutput = NULL;
	}
	if (mInput) {
		mInput->release();
		mInput = NULL;
	}

	IOAudioEngine::free();
}

void SOFAudioEngine::quiesce()
{
	if (mOutStarted)
		(void)port_asoc_pcm_quiesce(SOF_STREAM_PLAYBACK);
	if (mInStarted)
		(void)port_asoc_pcm_quiesce(SOF_STREAM_CAPTURE);
	releaseStreams();
}

void SOFAudioEngine::releaseStreams()
{
	mOutStarted = false;
	mInStarted = false;
}

bool SOFAudioEngine::willTerminate(IOService *provider, IOOptionBits options)
{
	mShutdown = true;

	/*
	 * 无条件双方向 quiesce（内部按 fe 状态判空，流未开时无害）：
	 * 不依赖 mOutStarted/mInStarted 标志与真实硬件状态同步 ——
	 * 关机阶段任何"标志说没开但硬件还在跑"的偏差都会挂住关断。
	 * ⚠️ 空指针风险：port_asoc_pcm_quiesce 内部全链判空（fe/substream/
	 * runtime/hstream），无流时直接返回，不触碰已释放对象。
	 */
	(void)port_asoc_pcm_quiesce(SOF_STREAM_PLAYBACK);
	(void)port_asoc_pcm_quiesce(SOF_STREAM_CAPTURE);
	releaseStreams();

	return IOAudioEngine::willTerminate(provider, options);
}

bool SOFAudioEngine::initHardware(IOService *provider)
{
	IOAudioSampleRate rate;

	if (!IOAudioEngine::initHardware(provider))
		return false;

	setDescription("Intel Smart Sound Technology Audio");

	rate.whole = mRate;
	rate.fraction = 0;
	setSampleRate(&rate);
	/* IOAUDIO 契约缺口 #2：混音调度提前量（VoodooHDA=32 帧） */
	setSampleLatency(32);

	setClockIsStable(true);
	/*
	 * 混音调度提前量（VoodooHDA 同值 64 帧 = 1.3ms@48k）：
	 * 告诉 CoreAudio 混音写入应领先硬件 I/O head 多少帧。
	 * setSampleOffset(0) 会让 CoreAudio 贴着播放头写环 → 写位置追上
	 * DMA 读位置 → 数据撕裂 → 持续爆音（2026-12-20 20:4x 实测）。
	 * ⚠️ 采集侧同样需要（VoodooHDA 同值）。
	 */
	setSampleOffset(64);
	setInputSampleOffset(64);

	if (!createStreams()) {
		sof_err("failed to create audio streams");
		return false;
	}

	if (!createControls())
		sof_warn("failed to create all audio controls");

	return true;
}

/*
 * The HAL divides by the frame size of the stream's *current* format when it
 * registers its I/O buffer (IOAudioEngineUserClient::registerClientBuffer64),
 * so a zeroed format is a guaranteed divide-by-zero panic.  Make sure the
 * stream really carries the default format, with a direct fallback.
 */
static void sof_set_stream_format(IOAudioStream *stream, IOAudioStreamFormat *fmt,
				  IOAudioStreamFormatExtension *fmt_ex,
				  const char *name)
{
	const IOAudioStreamFormat *cur;
	IOReturn ret, retry = kIOReturnSuccess;

	ret = stream->setFormat(fmt, fmt_ex);
	cur = stream->getFormat();

	if (ret != kIOReturnSuccess || !cur || cur->fNumChannels == 0) {
		retry = stream->setFormat(fmt, fmt_ex, false);
		cur = stream->getFormat();
		sof_warn("%s: setFormat rc=0x%x retry rc=0x%x ch=%u", name,
			 ret, retry, cur ? cur->fNumChannels : 0);
	}

	if (!cur || cur->fNumChannels == 0) {
		IOAudioStreamFormat *w = (IOAudioStreamFormat *)cur;

		sof_warn("%s: forcing the default stream format", name);
		if (w) {
			*w = *fmt;
			*(IOAudioStreamFormatExtension *)stream->getFormatExtension() = *fmt_ex;
		}
		return;
	}

	sof_info("%s: format ch=%u depth=%u/%u", name, cur->fNumChannels,
		 cur->fBitDepth, cur->fBitWidth);
}

/*
 * 引擎环几何下限（alsa/pcm.c 的 sof_pcm_open 用，声明在文件头部）：
 * 拓扑声明的 buffer_size_max（PCM1C = 64KiB）小于 IOAudio 几何不变量
 * 要求的输入环 128KiB，open 时须把 hw 约束抬到这个下限，否则采集
 * hw_params refine -EINVAL（2026-12-26 实测 -22）。
 * ⚠️ 空指针风险：纯标量返回，无指针参与。
 */
extern "C" unsigned int port_ioa_min_ring_bytes(int direction)
{
	if (direction == SOF_STREAM_CAPTURE)
		return SOF_IN_RING_BYTES;
	if (direction == SOF_STREAM_PLAYBACK)
		return SOF_RING_BYTES;
	return 0;
}

bool SOFAudioEngine::createStreams()
{
	IOAudioStreamFormat format;
	IOAudioStreamFormatExtension formatEx;
	IOAudioSampleRate rates[SOF_NUM_RATES];
	uint32_t rate_values[SOF_NUM_RATES] = { 48000 };
	/*
	 * 输出只声明 32 位容器格式（24-in-32 / 32）：帧长恒 8B，
	 * numSampleFramesPerBuffer = 65536/8 = 8192 永不漂移。
	 * 16-bit 容器（帧长 4B）会把引擎几何改成 16384 帧 —— 而输入环
	 * 是按 8192 帧建的，几何错配会让输入 IO 的位置空间重新越界
	 * （这正是 2026-12-25 panic 三连的机制，几何必须冻结）。
	 */
	uint16_t depths[2] = { 24, 32 };
	int i, d;

	if (sof_dma_alloc(&mOutRing, SOF_RING_BYTES) < 0) {
		sof_err("failed to allocate the playback ring");
		return false;
	}
	if (sof_dma_alloc(&mInRing, SOF_IN_RING_BYTES) < 0) {
		sof_err("failed to allocate the capture ring");
		return false;
	}

	for (i = 0; i < SOF_NUM_RATES; i++) {
		rates[i].whole = rate_values[i];
		rates[i].fraction = 0;
	}

	mOutput = new IOAudioStream;
	if (!mOutput || !mOutput->initWithAudioEngine(this, kIOAudioStreamDirectionOutput, 1)) {
		sof_err("failed to create the output stream");
		return false;
	}
	setSampleLatency(32);	/* 契约缺口：IOAudioFamily 调度提前量（VoodooHDA 同值） */
	mOutput->setSampleBuffer(mOutRing.vaddr, mOutRing.size);

	mInput = new IOAudioStream;
	if (!mInput || !mInput->initWithAudioEngine(this, kIOAudioStreamDirectionInput, 1)) {
		sof_err("failed to create the input stream");
		return false;
	}
	mInput->setSampleBuffer(mInRing.vaddr, mInRing.size);

	bzero(&format, sizeof(format));
	format.fNumChannels = mChannels;
	format.fSampleFormat = kIOAudioStreamSampleFormatLinearPCM;
	format.fNumericRepresentation = kIOAudioStreamNumericRepresentationSignedInt;
	format.fAlignment = kIOAudioStreamAlignmentLowByte;
	format.fByteOrder = kIOAudioStreamByteOrderLittleEndian;
	format.fIsMixable = true;

	bzero(&formatEx, sizeof(formatEx));
	formatEx.fVersion = kFormatExtensionCurrentVersion;
	formatEx.fFramesPerPacket = 1;

	for (d = 0; d < 2; d++) {
		format.fBitDepth = depths[d];
		/* 24 bit samples are carried in 32 bit containers */
		format.fBitWidth = 32;
		/*
		 * 24 bit data in a 32 bit container is MSB aligned, both in the
		 * HD-Audio stream format and in the SOF S24_4LE frame format.
		 */
		format.fAlignment = (depths[d] == 24) ?
				    kIOAudioStreamAlignmentHighByte :
				    kIOAudioStreamAlignmentLowByte;
		formatEx.fBytesPerPacket = format.fNumChannels * (format.fBitWidth / 8);

		for (i = 0; i < SOF_NUM_RATES; i++)
			mOutput->addAvailableFormat(&format, &formatEx, &rates[i], &rates[i]);
	}

	/*
	 * 采集只声明 DMIC 管线真正支持的格式：4 声道 / s32le / 48 kHz。
	 * 之前给它 2 声道 24 位，固件会以 -EINVAL 拒绝 PCM_PARAMS。
	 */
	format.fNumChannels = mInChannels;
	format.fBitDepth = mInBitDepth;
	format.fBitWidth = mInBitWidth;
	format.fAlignment = kIOAudioStreamAlignmentLowByte;
	formatEx.fBytesPerPacket = mInChannels * (mInBitWidth / 8);
	for (i = 0; i < SOF_NUM_RATES; i++)
		mInput->addAvailableFormat(&format, &formatEx, &rates[i], &rates[i]);

	/* default to 24 valid bits in a 32 bit container, as the ES8336 path */
	format.fNumChannels = mChannels;
	format.fBitDepth = 24;
	format.fBitWidth = 32;
	format.fAlignment = kIOAudioStreamAlignmentHighByte;
	formatEx.fBytesPerPacket = format.fNumChannels * 4;
	sof_set_stream_format(mOutput, &format, &formatEx, "output");

	/* 采集默认格式与 DMIC 一致 */
	format.fNumChannels = mInChannels;
	format.fBitDepth = mInBitDepth;
	format.fBitWidth = mInBitWidth;
	format.fAlignment = kIOAudioStreamAlignmentLowByte;
	formatEx.fBytesPerPacket = mInChannels * (mInBitWidth / 8);
	sof_set_stream_format(mInput, &format, &formatEx, "input");

	addAudioStream(mOutput);
	addAudioStream(mInput);

	/*
	 * the engine buffer is the DSP host ring。
	 * 几何不变量：8192 帧 = 输出环(64KB/8B) = 输入环(128KB/16B)，
	 * IOAudioFamily 对输入/输出共用这一个值（performClientIO 入口
	 * 校验 + readInputSamples 回绕切分都基于它），永不随格式漂移。
	 */
	setNumSampleFramesPerBuffer(SOF_ENGINE_FRAMES);

	return true;
}

/*
 * 控制（音量/静音/选择器）注册。
 *
 * CoreAudio 把 IOAudioLevelControl 按“声道”合成主音量：只有左声道而没有
 * 右声道时，系统设置里的输出音量滑块会保持灰色不可调。参考 VoodooHDA 的
 * 做法，左右声道各建一个 volume control，并给每个 control 分配互不相同的
 * control ID（重复的 ID 会让 CoreAudio 无法把控件和通道对应起来）。
 */
bool SOFAudioEngine::createControls()
{
	IOAudioLevelControl *volume;
	IOAudioToggleControl *mute;
	IOAudioSelectorControl *selector;

	/* ---- 输出：左/右音量 ---- */
	volume = IOAudioLevelControl::createVolumeControl(SOF_DEFAULT_VOLUME, 0, 100,
			SOF_VOLUME_MIN_DB, 0,
			kIOAudioControlChannelIDDefaultLeft, "Left", 0,
			kIOAudioControlUsageOutput);
	if (volume) {
		volume->setValueChangeHandler((IOAudioControl::IntValueChangeHandler)
					      &SOFAudioEngine::outputVolumeChanged, this);
		addDefaultAudioControl(volume);
		volume->release();
	}

	volume = IOAudioLevelControl::createVolumeControl(SOF_DEFAULT_VOLUME, 0, 100,
			SOF_VOLUME_MIN_DB, 0,
			kIOAudioControlChannelIDDefaultRight, "Right", 1,
			kIOAudioControlUsageOutput);
	if (volume) {
		volume->setValueChangeHandler((IOAudioControl::IntValueChangeHandler)
					      &SOFAudioEngine::outputVolumeChanged, this);
		addDefaultAudioControl(volume);
		volume->release();
	}

	/* ---- 输出：静音（作用于全部声道） ---- */
	mute = IOAudioToggleControl::createMuteControl(false,
			kIOAudioControlChannelIDAll, "All",
			2, kIOAudioControlUsageOutput);
	if (mute) {
		mute->setValueChangeHandler((IOAudioControl::IntValueChangeHandler)
					    &SOFAudioEngine::outputMuteChanged, this);
		addDefaultAudioControl(mute);
		mute->release();
	}

	/* ---- 输出：扬声器选择器（让系统把它当成内置扬声器） ---- */
	selector = IOAudioSelectorControl::createOutputSelector(
			kIOAudioSelectorControlSelectionValueExternalSpeaker,
			kIOAudioControlChannelIDAll, "All", 3);
	if (selector) {
		selector->addAvailableSelection(
			kIOAudioSelectorControlSelectionValueExternalSpeaker,
			"Speaker");
		addDefaultAudioControl(selector);
		selector->release();
	}

	/* ---- 输入：左/右音量 ---- */
	volume = IOAudioLevelControl::createVolumeControl(SOF_DEFAULT_VOLUME, 0, 100,
			SOF_VOLUME_MIN_DB, 0,
			kIOAudioControlChannelIDDefaultLeft, "Left", 4,
			kIOAudioControlUsageInput);
	if (volume) {
		volume->setValueChangeHandler((IOAudioControl::IntValueChangeHandler)
					      &SOFAudioEngine::inputVolumeChanged, this);
		addDefaultAudioControl(volume);
		volume->release();
	}

	volume = IOAudioLevelControl::createVolumeControl(SOF_DEFAULT_VOLUME, 0, 100,
			SOF_VOLUME_MIN_DB, 0,
			kIOAudioControlChannelIDDefaultRight, "Right", 5,
			kIOAudioControlUsageInput);
	if (volume) {
		volume->setValueChangeHandler((IOAudioControl::IntValueChangeHandler)
					      &SOFAudioEngine::inputVolumeChanged, this);
		addDefaultAudioControl(volume);
		volume->release();
	}

	/* ---- 输入：静音 ---- */
	mute = IOAudioToggleControl::createMuteControl(false,
			kIOAudioControlChannelIDAll, "All",
			6, kIOAudioControlUsageInput);
	if (mute) {
		mute->setValueChangeHandler((IOAudioControl::IntValueChangeHandler)
					    &SOFAudioEngine::inputMuteChanged, this);
		addDefaultAudioControl(mute);
		mute->release();
	}

	/* ---- 输入：麦克风选择器 ---- */
	selector = IOAudioSelectorControl::createInputSelector(
			kIOAudioSelectorControlSelectionValueInternalMicrophone,
			kIOAudioControlChannelIDAll, "All", 7);
	if (selector) {
		selector->addAvailableSelection(
			kIOAudioSelectorControlSelectionValueInternalMicrophone,
			"Internal Microphone");
		addDefaultAudioControl(selector);
		selector->release();
	}

	return true;
}

/* engine-side diagnostics, published on the engine object in IORegistry */
static unsigned long g_eng_attempts;
/* 同一份启动日志也写到 PCI provider（HDAS 节点），方便直接 ioreg 查看 */
static IOService *g_diag_sink;

static void sof_eng_publish_one(IOService *target, const char *msg, int result)
{
	char buf[64];
	char key[16];
	unsigned int i;

	snprintf(buf, sizeof(buf), "%d", result);
	target->setProperty("SOF-EngResult", buf);
	if (msg)
		target->setProperty("SOF-EngMsg", msg);

	for (i = 0; i < 120; i++) {
		snprintf(key, sizeof(key), "SOF-Log%u", i);
		target->setProperty(key, port_log_entry(i));
	}
}

static void sof_eng_publish(IOService *target, const char *msg, int result)
{
	if (!target)
		return;

	sof_eng_publish_one(target, msg, result);
	if (g_diag_sink && g_diag_sink != target)
		sof_eng_publish_one(g_diag_sink, msg, result);
}

IOReturn SOFAudioEngine::performFormatChange(IOAudioStream *stream,
					     const IOAudioStreamFormat *newFormat,
					     const IOAudioSampleRate *newRate)
{
	if (!newFormat)
		return kIOReturnBadArgument;

	if (getState() == kIOAudioEngineRunning) {
		sof_err("format change while the engine is running");
		return kIOReturnBusy;
	}

	/*
	 * SSP 的 MCLK/BCLK 是按 48 kHz 配的（19.2 MHz / 2.4 MHz），
	 * 44.1 kHz 在这里没有合法分频。拒绝未列出的采样率，让 HAL 回退到
	 * 我们声明支持的 48 kHz，而不是带着错误时钟启动后整块设备不可用。
	 */
	if (newRate && newRate->whole && newRate->whole != 48000) {
		sof_warn("rejecting %u Hz (SSP runs at 48000)", newRate->whole);
		return kIOReturnUnsupported;
	}

	/* the initial setFormat() carries no rate; keep the engine default */
	if (newRate && newRate->whole)
		mRate = newRate->whole;

	/*
	 * 引擎几何冻结（SOF_ENGINE_FRAMES，见文件头注释）：两个方向共用
	 * numSampleFramesPerBuffer，它必须永不漂移。输出容器一律 32 位
	 * （帧长 8B），输入容器一律 32 位（帧长 16B）——容器位数不是 32
	 * 的协商一律拒绝，让 HAL 回退到声明的格式。
	 */
	if (newFormat->fBitWidth != 32) {
		sof_warn("rejecting %u-bit container (32-bit fixed)", newFormat->fBitWidth);
		return kIOReturnUnsupported;
	}

	if (stream == mInput) {
		/*
		 * DMIC 管线（tplg PCM1C）固定 4 声道，其他声道数一律拒绝，
		 * 让 HAL 回退到我们声明的那一种格式。
		 *
		 * DMA 环的实际样本格式由固件/ALSA 协商决定（DAI link fixup
		 * 把 PCM1C 固定成 S24_4LE：32 位容器内低 24 位有效，符号位
		 * bit23）。CoreAudio 若要求 32 位有效位深，我们无法按 32 位
		 * 缩放解释这块环（会整体 -48dB 衰减），拒绝让 HAL 回退到
		 * 声明的 24/32 格式。
		 */
		if (newFormat->fNumChannels != SOF_IN_CHANNELS) {
			sof_warn("rejecting %u ch capture (DMIC needs %u)",
				 newFormat->fNumChannels, SOF_IN_CHANNELS);
			return kIOReturnUnsupported;
		}
		if (newFormat->fBitDepth != 24) {
			sof_warn("rejecting %u-bit capture (DMIC ring is S24_4LE)",
				 newFormat->fBitDepth);
			return kIOReturnUnsupported;
		}

		mInChannels = (uint16_t)newFormat->fNumChannels;
		mInBitDepth = (uint16_t)newFormat->fBitDepth;
		mInBitWidth = (uint16_t)newFormat->fBitWidth;
		mInFrameBytes = (uint32_t)mInChannels * (mInBitWidth / 8);
		if (!mInFrameBytes)
			return kIOReturnBadArgument;

		sof_info("format change: %u Hz, %u/%u bit, %u ch (capture-DMIC)",
			 mRate, mInBitDepth, mInBitWidth, mInChannels);
		return kIOReturnSuccess;
	}

	mChannels = (uint16_t)newFormat->fNumChannels;
	mBitDepth = (uint16_t)newFormat->fBitDepth;
	mBitWidth = (uint16_t)newFormat->fBitWidth;
	mFrameBytes = (uint32_t)mChannels * (mBitWidth / 8);

	if (!mFrameBytes)
		return kIOReturnBadArgument;

	/*
	 * 几何不再随格式重算（环按最大帧长 8B 建，8192 帧恒成立）。
	 * numSampleFramesPerBuffer 在 createStreams 里一次性设定。
	 */

	sof_info("format change: %u Hz, %u/%u bit, %u ch", mRate, mBitDepth,
		 mBitWidth, mChannels);

	{
		char fmt[48];

		snprintf(fmt, sizeof(fmt), "%u Hz, %u/%u bit, %u ch",
			 mRate, mBitDepth, mBitWidth, mChannels);
		setProperty("SOF-Fmt", fmt);
	}

	return kIOReturnSuccess;
}

/*
 * The DMA ring of the engine is also the ALSA runtime buffer, so Linux'
 * hw_params() builds the SDn buffer descriptor list on exactly the memory
 * IOAudio writes the mixed samples into.  The period count only has to
 * divide the ring and be a multiple of the frame size.
 */
static uint32_t sof_period_bytes(const sof_dma_buf_t *ring, uint32_t frame_bytes)
{
	uint32_t period_bytes = ring->size / SOF_PERIODS;

	period_bytes -= period_bytes % frame_bytes;
	if (!period_bytes)
		period_bytes = frame_bytes;

	return period_bytes;
}

IOReturn SOFAudioEngine::performAudioEngineStart()
{
	IOReturn result = kIOReturnSuccess;
	uint32_t period_bytes;
	char cnt[24];

	g_eng_attempts++;
	snprintf(cnt, sizeof(cnt), "%lu", g_eng_attempts);
	setProperty("SOF-EngCount", cnt);
	sof_eng_publish(this, "start", 0);

	/*
	 * 打开固件 DEBUG 日志（幂等，失败不阻塞启动）：host copier 的
	 * copy/params/trigger 都是 comp_dbg 级，INFO 下完全不可见——
	 * 这是定位"host copier 不搬运"的关键观测面。
	 */
	{
		static bool s_dbg_level_set;

		if (!s_dbg_level_set) {
			int lvl_ret = port_fw_trace_debug_level(4);

			s_dbg_level_set = true;
			sof_warn("fw trace level -> DEBUG(4): %d", lvl_ret);
		}
	}

	/*
	 * 重使能 PPCTL 处理管道（GPROCEN|PIE，幂等）：fw boot 的控制器
	 * reset 清掉后本移植没有 PM 框架来重开——不重开则 SDn 处于耦合
	 * 模式，数据不进 DSP 视野，host copier 无数据可搬（无声）。
	 */
	{
		int pp_ret = port_hda_ppcap_enable(true);

		sof_warn("PPCTL GPROCEN re-enabled: %d", pp_ret);
	}

	/*
	 * 初始时间戳（VoodooHDA 同款：start 先打一次 false）—— 给
	 * CoreAudio 一个 fLastLoopTime 初始基准，否则首次绕回前 status
	 * 里的时间戳是陈旧值，CoreAudio 的对齐起点错误。
	 */
	takeTimeStamp(false);

	if (!mFrameBytes) {
		sof_err("invalid frame size");
		return kIOReturnBadArgument;
	}

	period_bytes = sof_period_bytes(&mOutRing, mFrameBytes);

	/*
	 * Run the Linux front-end PCM sequence (open, hw_params, prepare,
	 * trigger).  This is what programs the host SDn DMA and sends the
	 * STREAM_PCM_PARAMS IPC with the page table of this ring.
	 */
	if (port_asoc_pcm_start(SOF_STREAM_PLAYBACK, mRate, mChannels, mBitDepth,
				mBitWidth, mOutRing.vaddr, mOutRing.paddr,
				mOutRing.size, period_bytes) < 0) {
		sof_err("playback PCM start failed");
		releaseStreams();
		sof_eng_publish(this, "playback PCM start failed", -3);
		return kIOReturnError;
	}
	mOutStarted = true;

	/* 记录“只有播放”时 SDn 是否真的在搬运数据 */
	IOSleep(20);
	port_asoc_pcm_debug(SOF_STREAM_PLAYBACK);

	if (!sof_es8336_present())
		sof_warn("ES8336 is not ready: %s", sof_es8336_status());

	if (SOF_ENABLE_CAPTURE) {
		uint32_t in_period = sof_period_bytes(&mInRing, mInFrameBytes);
		int cap_ret;

		cap_ret = port_asoc_pcm_start(SOF_STREAM_CAPTURE, mRate, mInChannels,
					      mInBitDepth, mInBitWidth, mInRing.vaddr,
					      mInRing.paddr, mInRing.size, in_period);
		if (cap_ret < 0) {
			/*
			 * 采集启动失败必须落到 IORegistry：内核 log 会被环形
			 * 缓冲覆盖，StartSteps 的 capture=1 只是宏值不是结果
			 * （2026-12-26 实测：失败被吞 → 固件从未收到采集的
			 * params/trigger → DMIC 管线未启动 → 环全零）。
			 */
			sof_warn("capture PCM start failed: %d", cap_ret);
			sof_eng_publish(this, "capture PCM start failed", (int)cap_ret);
		} else {
			mInStarted = true;
		}

		/* 采集启动后再次采样，确认播放有没有被采集路径影响 */
		IOSleep(20);
		if (mInStarted)
			port_asoc_pcm_debug(SOF_STREAM_CAPTURE);
		port_asoc_pcm_debug(SOF_STREAM_PLAYBACK);
	}

	if (result == kIOReturnSuccess) {
		char steps[96];

		snprintf(steps, sizeof(steps), "pcm started, capture=%d",
			 SOF_ENABLE_CAPTURE);
		setProperty("SOF-StartSteps", steps);
	}

	takeTimeStamp(false);

	sof_info("engine started (%u Hz, %u bit, %u ch)", mRate, mBitDepth, mChannels);



	return kIOReturnSuccess;
}

/*
 * IOAudioEngine.h 权威契约（122 行起）：共享 status 的 fCurrentLoopCount 与
 * fLastLoopTime 必须由驱动维护 —— fLastLoopTime 是"引擎绕回缓冲起点那一刻"
 * 的时间戳，"必须尽可能精确，它是整个音频系统 timer 与同步机制的基础"。
 *
 * 此前每 10ms 无条件 takeTimeStamp(false/true)：把 fLastLoopTime 刷成了
 * "任意 10ms 时刻"而非"真正的绕回时刻" —— CoreAudio 用
 * 引擎位置 = 绕回点 + (now - fLastLoopTime) × Fs 推算进度，
 * 基准被反复重写 → 算出的引擎位置永远在 0~480 帧间打转 →
 * 提交指针不推进 → 反复提交 ring 开头内容 → "所有持续的声音都是第一声"
 * （用户 19:2x 观察原话）+ "不不不"。
 *
 * 正确做法（VoodooHDA：每 DMA 绕回中断 takeTimeStamp(true)）：
 * 只在 LPIB 真正回绕的那一刻调 takeTimeStamp(true)，其余时刻不做任何事。
 * 10ms 采样间隔 < 42.7ms 环周期（2048帧@48k），回绕不会漏采。
 * ⚠️ 空指针风险：纯静态标量运算；mFrameBytes 为 0 时走 8B 兜底。
 */
/*
 * fLastLoopTime 必须是"精确的绕回时刻"（CoreAudio 以它为基准推算引擎
 * 进度，sample-accurate）。10ms timer 直接 takeTimeStamp(now) 的误差
 * 高达 ±10ms（42.7ms 周期的 23%）—— CoreAudio 无法对齐 → 降级提交
 * 静音（2026-12-20 20:03 实测：mix 全 0、无声）。
 * 这里用 LPIB 内插：绕回发生在两次 tick 之间，精确时刻 =
 * 上次 tick 时刻 + (环字节数 - 上次 LPIB) 的播放时长。
 * takeTimeStamp(true, &ts) 把内插时刻写入 fLastLoopTime。
 * ⚠️ 空指针风险：纯静态标量运算；除数有下限保护。
 */
void SOFAudioEngine::refreshTimestamp()
{
	static uint64_t s_wraps;	/* 已记账的绕回圈数 = loopCount */
	static bool s_have;

	if (getState() != kIOAudioEngineRunning)
		return;

	AbsoluteTime now;
	uint64_t now_ns = 0;

	clock_get_uptime(&now);
	absolutetime_to_nanoseconds(now, &now_ns);

	{
		/*
		 * 框架严格语义：takeTimeStamp(true) 只在真绕回时调（loopCount
		 * 严格 = 圈数）。per-period 模式（每 10.6ms true）会让 loopCount
		 * 4 倍速虚涨 → CoreAudio 推算的引擎消耗速率 4× → 它的提交被迫
		 * 疯狂追赶 → 提交序列出现缺口/重复交错 → 每个音都拖长
		 * （2026-12-20 20:5x 实测：ClipProbe 缺口 1143→1708 缺 564 帧）。
		 *
		 * ⚠️ 2026-12-26 根因教训：port_asoc_pcm_position() 返回的是
		 *   累计字节位置（单调递增，绕回时内部已累加 ring_bytes），
		 *   不是"环内 LPIB"。旧代码 (lpib = pos / frame_bytes) 并用
		 *   lpib < s_last 判绕回 → 累计值永不回绕 → takeTimeStamp(true)
		 *   从未执行 → status->fCurrentLoopCount 恒 0 → HAL 自己的
		 *   loopCount 很快就超出 [fCurrentLoopCount, +5] 信任窗口
		 *   (kLoopCountMaximumDifference) → 每次 performClientIO 都被
		 *   kIOReturnIsoTooOld 拒绝 → clip 冻结（实测每次启动只正常
		 *   ~0.85s = 5 圈，之后永久静音）。绕回量必须由累计位置除以
		 *   ring_bytes 得出。
		 * ⚠️ 空指针风险：纯静态标量运算；除数有下限保护。
		 */
		uint32_t frame_bytes = mFrameBytes ? mFrameBytes : 8;
		uint64_t rate = mRate ? mRate : 48000;
		uint64_t bytes_per_sec = rate * frame_bytes;
		uint64_t ring_bytes = (uint64_t)getNumSampleFramesPerBuffer() *
				      frame_bytes;
		uint64_t pos = port_asoc_pcm_position(SOF_STREAM_PLAYBACK);
		uint64_t wraps = (ring_bytes && pos) ? (pos / ring_bytes) : 0;

		if (!s_have) {
			s_wraps = wraps;
			s_have = true;
		} else if (ring_bytes && bytes_per_sec && wraps > s_wraps) {
			/*
			 * 绕回发生在刚才那个 10ms tick 窗口内；用当前位置在
			 * 环内的偏移内插精确绕回时刻：wrap_ts = now - into/rate
			 * （sample-accurate 级；tick 10ms << 环周期 170ms）。
			 * 逐圈补 true：调度停顿亏欠多圈时保证 fCurrentLoopCount
			 * 与累计圈数严格一致，绝不多计（多计=4× 虚涨那类事故）。
			 */
			uint64_t into = pos % ring_bytes;
			uint64_t delta_ns = into * 1000000000ULL / bytes_per_sec;
			uint64_t wrap_ns = now_ns > delta_ns ? now_ns - delta_ns : 0;
			AbsoluteTime wrap_ts;

			nanoseconds_to_absolutetime(wrap_ns, &wrap_ts);
			while (s_wraps < wraps) {
				takeTimeStamp(true, &wrap_ts);
				s_wraps++;
			}
		}

		/* 引擎重启（acc 清零）时跟随复位，不回退成负差 */
		if (wraps < s_wraps)
			s_wraps = wraps;
	}
}

/* Bring-up aid: show whether the host DMA engines are actually moving. */
void SOFAudioEngine::publishPosition()
{
	char buf[420];
	uint64_t out = 0, in = 0, fw_pos = 0, dai_posn = 0;
	uint64_t in_dai_posn = 0, in_fw_pos = 0;
	uint32_t lpib = 0, ctl = 0, tag = 0, fmt = 0, amp_raw = 0, dpib = 0;

	g_pos_ticks++;

	/* 延迟 work 到期执行（70ms 防 pop 延迟的功放使能等） */
	port_delayed_work_tick();




	/* 固件 DMA-trace（主机内存 DRAM，安全）：每 50 tick 发布一块，8 块一轮 */
	{
		static unsigned int s_fwtrace_tick;
		static unsigned int s_fwtrace_chunk;
		static char s_fwtrace[28672];

		if (++s_fwtrace_tick % 50 == 1) {
			int ret = port_fw_trace_dump(s_fwtrace_chunk, s_fwtrace,
						     sizeof(s_fwtrace));

			if (ret == 0) {
				char nm[32];

				snprintf(nm, sizeof(nm), "SOF-FwTrace%u",
					 s_fwtrace_chunk);
				setProperty(nm, s_fwtrace);
				s_fwtrace_chunk++;
			} else if (ret == -ENODATA) {
				s_fwtrace_chunk = 0;	/* 一轮完整，从头再发 */
			} else if (ret == -ENODEV) {
				setProperty("SOF-FwTrace", "trace: not enabled");
			}
		}
	}



	if (mOutStarted)
		out = port_asoc_pcm_position(SOF_STREAM_PLAYBACK);
	if (mInStarted)
		in = port_asoc_pcm_position(SOF_STREAM_CAPTURE);

	if (mOutStarted) {
		(void)port_asoc_pcm_state(SOF_STREAM_PLAYBACK, &lpib, &ctl, &tag,
					  &fmt, &fw_pos, &dai_posn, &dpib);

		/*
		 * LPIB 速率（字节/秒，环绕感知）：此前用 0.3~2s 间隔采样
		 * 16KB（42.7ms 绕一圈）的 LPIB 得到"随机跳变"，无法区分
		 * 全速与饿死——那是采样混叠。这里在 10ms tick 内差分，
		 * 才是 DMA 的真实速率。线速参考：48k×2ch×4B = 384000 B/s。
		 * ⚠️ 空指针风险：纯静态标量运算，无解引用。
		 */
		{
			static uint32_t s_last_lpib;
			static unsigned long s_last_tick;
			static long s_rate;
			static bool s_have;

			if (s_have && g_pos_ticks > s_last_tick) {
				long delta = (long)lpib - (long)s_last_lpib;
				unsigned long ring_bytes =
					(unsigned long)getNumSampleFramesPerBuffer() *
					(mFrameBytes ? mFrameBytes : 8);
				if (delta < -(long)ring_bytes / 2)
					delta += (long)ring_bytes;
				else if (delta > (long)ring_bytes / 2)
					delta -= (long)ring_bytes;
				/* tick=10ms：B/s = delta / (ticks*0.01) */
				s_rate = delta * 100 /
					 (long)(g_pos_ticks - s_last_tick);
			}
			s_last_lpib = lpib;
			s_last_tick = g_pos_ticks;
			s_have = true;
			g_out_lpib_rate = s_rate;
		}
	}

	if (mInStarted) {
		uint32_t in_lpib = 0;

		(void)port_asoc_pcm_state(SOF_STREAM_CAPTURE, &in_lpib, NULL,
					  NULL, NULL, &in_fw_pos,
					  &in_dai_posn, NULL);
		{
			static uint32_t s_last_lpib;
			static unsigned long s_last_tick;
			static long s_rate;
			static bool s_have;

			if (s_have && g_pos_ticks > s_last_tick) {
				long delta = (long)in_lpib - (long)s_last_lpib;
				/* 采集环绕回检测按真实环大小（128KB），勿硬编码 */
				unsigned long ring_bytes =
					(unsigned long)mInRing.size;

				if (delta < -(long)ring_bytes / 2)
					delta += (long)ring_bytes;
				else if (delta > (long)ring_bytes / 2)
					delta -= (long)ring_bytes;
				s_rate = delta * 100 /
					 (long)(g_pos_ticks - s_last_tick);
			}
			s_last_lpib = in_lpib;
			s_last_tick = g_pos_ticks;
			s_have = true;
			g_in_lpib_rate = s_rate;
		}
	}

	/* 功放使能脚电平侦测（GPP_D1 的 PADCFG0 bit0） */
	amp_raw = port_es8336_amp_raw();

	snprintf(buf, sizeof(buf),
		 "out=%llu in=%llu tick=%lu clip=%lu conv=%lu tag=%u fmt=0x%x "
		 "ctl=0x%x lpib=%u dpib=%u fw_pos=%llu dai_posn=%llu "
		 "amp=0x%08x ring=0x%llx lrate=%ld crate=%ld "
		 "pp=%08x "
		 "cf=%u cn=%u cmn=%d cmx=%d cnz=%u%% "
		 "icf=%u icn=%u icmn=%d icmx=%d icnz=%u%% "
		 "ich0=%d/%d/%u%% ich1=%d/%d/%u%% "
		 "ich2=%d/%d/%u%% ich3=%d/%d/%u%%",
		 (unsigned long long)out, (unsigned long long)in,
		 g_pos_ticks, g_clip_calls, g_conv_calls, tag, fmt, ctl,
		 lpib, dpib, (unsigned long long)fw_pos,
		 (unsigned long long)dai_posn, amp_raw,
		 (unsigned long long)mOutRing.paddr,
		 g_out_lpib_rate, g_in_lpib_rate,
		 port_asoc_ppctl_read(),
		 g_clip_live_first, g_clip_live_num,
		 g_clip_live_mn, g_clip_live_mx, g_clip_live_nz,
		 g_conv_live_first, g_conv_live_num,
		 g_conv_live_mn, g_conv_live_mx, g_conv_live_nz,
		 g_conv_live_cmn[0], g_conv_live_cmx[0], g_conv_live_cnz[0],
		 g_conv_live_cmn[1], g_conv_live_cmx[1], g_conv_live_cnz[1],
		 g_conv_live_cmn[2], g_conv_live_cmx[2], g_conv_live_cnz[2],
		 g_conv_live_cmn[3], g_conv_live_cmx[3], g_conv_live_cnz[3]);
	{
		unsigned int pio_t = 0, pio_i = 0, pio_o = 0, ro = 0, ri = 0, re = 0;
		char buf2[820];
		char dbg[180];

		ioa_uc_io_stats(&pio_t, &pio_i, &pio_o, &ro, &ri, &re);
		dbg[0] = 0;
		ioa_uc_io_dbg_text(dbg, sizeof(dbg));
		snprintf(buf2, sizeof(buf2),
			 "%s pio=%u/%u/%u reg=%u/%u/%u %s",
			 buf, pio_t, pio_i, pio_o, ro, ri, re, dbg);
		setProperty("SOF-Pos", buf2);
	}

	/*
	 * IPC PCM_PARAMS 快照（并发安全通道）：comp_id 必须等于 host
	 * copier 组件 id、ptbl 必须 < 4G（SDn 32 位），任一不满足即解释
	 * 数据面全断。
	 */
	{
		char pbuf[128];

		if (port_ipc_params_diag_text(pbuf, sizeof(pbuf)) == 0)
			setProperty("SOF-IpcParams", pbuf);
	}

	/*
	 * spcm_bind 快照：caps 名与绑定的 widget/comp_id（IPC 寻址
	 * 必须是 host copier，否则数据面全断且零 ERROR）。
	 */
	{
		char bbuf[256];

		if (port_bind_diag_text(bbuf, sizeof(bbuf)) == 0)
			setProperty("SOF-Bind", bbuf);
	}
}

/*
 * float → SInt 转换辅助（clip 用）。S16 饱和 + 四舍五入；
 * S24/S32 落在 32 位容器的低位（S24_LE 布局，与 SSP format 0x31 一致）。
 */
static inline int16_t sof_clip_s16(float v)
{
	float s = v * 32768.0f;

	if (s > 32767.0f)
		s = 32767.0f;
	if (s < -32768.0f)
		s = -32768.0f;

	return (int16_t)(s >= 0.0f ? s + 0.5f : s - 0.5f);
}

static inline int32_t sof_clip_s32(float v)
{
	double s = (double)v * 2147483648.0;

	if (s > 2147483647.0)
		s = 2147483647.0;
	if (s < -2147483648.0)
		s = -2147483648.0;

	return (int32_t)(s >= 0.0 ? s + 0.5 : s - 0.5);
}

static inline int32_t sof_clip_s24(float v)
{
	double s = (double)v * 8388608.0;

	if (s > 8388607.0)
		s = 8388607.0;
	if (s < -8388608.0)
		s = -8388608.0;

	return (int32_t)(s >= 0.0 ? s + 0.5 : s - 0.5);
}

/*
 * VoodooHDA 同语义：返回环内位置（LPIB/frame_bytes，回绕）。
 * IOAudioFamily 原生支持回绕值（performErase 有 current<eraseHead
 * 分支；loopCount 由 takeTimeStamp(true) 独立维护）—— 勿改成
 * "累计帧数"：UInt32 会在 ~12.4h 后产生假回绕乱擦。
 */
UInt32 SOFAudioEngine::getCurrentSampleFrame()
{
	uint64_t pos;
	uint32_t frame_bytes;

	/* 两个方向帧长不同：播放 2ch/32bit，采集 4ch/32bit */
	if (mInStarted && !mOutStarted) {
		frame_bytes = mInFrameBytes ? mInFrameBytes : 16;
		pos = port_asoc_pcm_position(SOF_STREAM_CAPTURE);
	} else {
		frame_bytes = mFrameBytes ? mFrameBytes : 8;
		pos = port_asoc_pcm_position(SOF_STREAM_PLAYBACK);
	}

	/*
	 * 框架契约：返回环内帧位置（0 .. numSampleFramesPerBuffer-1），
	 * 不是累计帧数。port_asoc_pcm_position() 给的是累计字节——
	 * 必须对环取模（此前直接除 frame_bytes 返回累计值，erase 头 /
	 * stopEngineAtPosition 位置比较全部越界失真）。
	 */
	{
		uint32_t ringFrames = getNumSampleFramesPerBuffer();

		if (!ringFrames || !frame_bytes)
			return 0;
		return (UInt32)((pos / frame_bytes) % ringFrames);
	}
}

/*
 * clip：IOAudioFamily 混音好的 float（±1.0）→ 设备 SInt 格式写 DMA 环。
 * firstSampleFrame 为环内绝对帧号（框架按 numSampleFramesPerBuffer 回绕）。
 * 分段处理环回绕；按协商位宽 16/24/32 分支转换。
 * ⚠️ 空指针风险：mixBuf/sampleBuf/streamFormat 判空；环帧数非 0 才算
 * first 模数；src 索引由框架保证 ≤ mixBuf 容量。
 */
IOReturn SOFAudioEngine::clipOutputSamples(const void *mixBuf, void *sampleBuf,
					   UInt32 firstSampleFrame, UInt32 numSampleFrames,
					   const IOAudioStreamFormat *streamFormat,
					   IOAudioStream *audioStream)
{
	const float *src;
	UInt32 channels;
	UInt32 bitDepth;
	UInt32 sampleBytes;
	UInt32 ringFrames;
	UInt32 first;
	UInt32 remaining;

	g_clip_calls++;

	if (!mixBuf || !sampleBuf || !streamFormat)
		return kIOReturnBadArgument;

	channels = streamFormat->fNumChannels;
	bitDepth = streamFormat->fBitDepth;
	sampleBytes = streamFormat->fBitWidth / 8;
	ringFrames = getNumSampleFramesPerBuffer();

	if (!channels || !sampleBytes || !ringFrames)
		return kIOReturnBadArgument;

	if (streamFormat->fNumericRepresentation != kIOAudioStreamNumericRepresentationSignedInt)
		return kIOReturnUnsupported;

	first = firstSampleFrame;
	remaining = numSampleFrames;
	/*
	 * 防御钳制：框架保证 first < numSampleFramesPerBuffer 且回绕段
	 * 已由 clipIfNecessary 拆分（first + num <= ringFrames），这里
	 * 仍钳死 —— 上游异常退化为"丢一块"而不是写越界/读越界。
	 * mixBuf 与 sampleBuf 同为环位置索引（IOAudioFamily 输出模型：
	 * 客户端 float 环与设备环平行），first 钳制后 src 同步修正。
	 */
	if (first >= ringFrames || remaining > ringFrames - first) {
		static bool s_clip_clamp_warned;

		if (!s_clip_clamp_warned) {
			s_clip_clamp_warned = true;
			sof_warn("clip clamped: first=%u num=%u ring=%u",
				 firstSampleFrame, numSampleFrames, ringFrames);
		}
		if (first >= ringFrames)
			first = ringFrames - 1;
		if (remaining > ringFrames - first)
			remaining = ringFrames - first;
	}
	src = (const float *)mixBuf + (size_t)first * channels;

	/*
	 * 临时内容探针（2026-12-26 10:xx）：采样 HAL 提交的 mix 数据，确认
	 * clip 输入是否静音（历史出现过 "mix 全 0"）。所以下游链路 IPO
	 * 全正常而无声音时，必须确认数据源头。每次 clip 取前 1024 个
	 * float 统计：mn/mx（缩放到 s16 量纲）、非零占比 nz%。一次性
	 * 成本 ~1k 次比较，验证完即删。
	 * ⚠️ 空指针风险：src 由 mixBuf（已判空）+ first*channels 钳制后
	 *   得出，first < ringFrames 且 probe 读量为 remaining*channels。
	 */
	{
		UInt32 probe_n = remaining * channels;
		UInt32 k, nz = 0;
		int mn = 32767, mx = -32768;

		if (probe_n > 1024)
			probe_n = 1024;
		for (k = 0; k < probe_n; k++) {
			float v = src[k];
			int iv;

			if (v > 1.0f)
				v = 1.0f;
			if (v < -1.0f)
				v = -1.0f;
			iv = (int)(v * 32768.0f);
			if (iv < mn)
				mn = iv;
			if (iv > mx)
				mx = iv;
			if (iv != 0)
				nz++;
		}
		g_clip_live_first = first;
		g_clip_live_num = remaining;
		g_clip_live_mn = mn;
		g_clip_live_mx = mx;
		g_clip_live_nz = probe_n ? (nz * 100 / probe_n) : 0;
	}

	while (remaining) {
		UInt32 chunk = ringFrames - first;
		UInt32 samples;
		UInt8 *dst;
		UInt32 i;

		if (chunk > remaining)
			chunk = remaining;

		dst = (UInt8 *)sampleBuf + (first * channels * sampleBytes);
		samples = chunk * channels;

		switch (bitDepth) {
		case 16: {
			int16_t *out = (int16_t *)dst;

			for (i = 0; i < samples; i++)
				out[i] = sof_clip_s16(src[i]);
			break;
		}
		case 24: {
			int32_t *out = (int32_t *)dst;

			for (i = 0; i < samples; i++)
				out[i] = sof_clip_s24(src[i]);
			break;
		}
		case 32: {
			int32_t *out = (int32_t *)dst;

			for (i = 0; i < samples; i++)
				out[i] = sof_clip_s32(src[i]);
			break;
		}
		default:
			return kIOReturnUnsupported;
		}

		src += samples;
		remaining -= chunk;
		first = 0;
	}

	return kIOReturnSuccess;
}

/*
 * 采集：DMA 环（S32_LE）→ float（±1.0）交给 IOAudioFamily。
 *
 * 框架契约（IOAudioStream::readInputSamples，源码 1534-1599 行）：
 *   sampleBuf  设备 DMA 环，按 firstSampleFrame（环内帧号）读；
 *              调用方保证 firstSampleFrame < numSampleFramesPerBuffer，
 *              且与环末端之间的回绕由调用方拆成两次调用处理；
 *   destBuf    客户端 sourceBuffer，调用方已按环位置预偏移
 *              （wrap 段调用传的是 sourceBuffer + 偏移后的指针），
 *              驱动必须【从索引 0 线性填】numSampleFrames × channels
 *              个 float —— VoodooHDA convertInputSamples 同款写法。
 *
 * ⚠️ 此前两个致命错误（233745 panic：coreaudiod 写越界 4.6KB）：
 *   1) dst = destBuf + first*channels —— 把环位置当成 dest 索引，
 *      写指针从 +107KB 起步冲出客户端注册缓冲（dest 契约是"从 0
 *      线性填"，框架的预偏移语义与此正好相反）；
 *   2) 输入环几何（2048 帧）与 numSampleFramesPerBuffer（8192 帧）
 *      错配 —— firstSampleFrame 是播放环位置，最大 8191。
 *   写越界落在已映射内存时不崩、静默写坏相邻内核对象：
 *   235153（mobileassetd）/ 235732（audiomxd）先后崩在
 *   csblob_get_der_entitlements 正是被写坏的受害者 —— 谁解析谁中弹。
 * ⚠️ 空指针风险：sampleBuf/destBuf/streamFormat 判空在前；
 *   first/num 全部钳制后才参与索引，宁可少交数据也不越界。
 */
IOReturn SOFAudioEngine::convertInputSamples(const void *sampleBuf, void *destBuf,
					     UInt32 firstSampleFrame, UInt32 numSampleFrames,
					     const IOAudioStreamFormat *streamFormat,
					     IOAudioStream *audioStream)
{
	const int32_t *src;
	float *dst;
	UInt32 channels;
	UInt32 ringFrames;
	UInt32 i, n;

	g_conv_calls++;

	if (!sampleBuf || !destBuf || !streamFormat)
		return kIOReturnBadArgument;

	channels = streamFormat->fNumChannels;

	/*
	 * 输入环物理格式固定 s32le（DMIC 4ch），非 32 位容器的协商
	 * 不可能出现在这条路上（performFormatChange 已拒绝），防御兜底。
	 */
	if (!channels || streamFormat->fBitWidth != 32)
		return kIOReturnBadArgument;

	if (streamFormat->fNumericRepresentation != kIOAudioStreamNumericRepresentationSignedInt)
		return kIOReturnUnsupported;

	if (!mInFrameBytes)
		return kIOReturnBadArgument;

	ringFrames = mInRing.size / mInFrameBytes;
	if (!ringFrames)
		return kIOReturnBadArgument;

	/*
	 * 防御钳制：几何统一后框架保证 first < ringFrames 且
	 * first + numSampleFrames <= ringFrames（回绕段已拆分），
	 * 这里仍钳死 —— 任何上游异常都退化为"少交一帧"而不是越界写。
	 * 钳制发生说明上游传了越界位置/帧数（几何失配回归），打点留痕。
	 * 注意：钳制后框架仍按原 numSampleFrames 记账（VBR 包装按值
	 * 传递），尾部会是旧数据 —— 只是一次性日志告警，不静默带病。
	 */
	if (firstSampleFrame >= ringFrames || numSampleFrames > ringFrames - firstSampleFrame) {
		static bool s_conv_clamp_warned;

		if (!s_conv_clamp_warned) {
			s_conv_clamp_warned = true;
			sof_warn("convert clamped: first=%u num=%u ring=%u "
				 "(geometry regression!)",
				 firstSampleFrame, numSampleFrames, ringFrames);
		}
		if (firstSampleFrame >= ringFrames)
			firstSampleFrame = ringFrames - 1;
		if (numSampleFrames > ringFrames - firstSampleFrame)
			numSampleFrames = ringFrames - firstSampleFrame;
	}

	src = (const int32_t *)sampleBuf + (size_t)firstSampleFrame * channels;
	dst = (float *)destBuf;
	n = (size_t)numSampleFrames * channels;

	/*
	 * 临时内容探针：采样即将转换的采集环数据（S24_4LE，低 24 位有效），
	 * 分通道统计 s16 量纲（s24 >> 8）的 min/max 与非零占比 —— 判断
	 * "麦克风没声"是环里真没信号，还是个别通道被固件音量/开关静音，
	 * 还是缩放错误。验证完即删。
	 * ⚠️ 越界防护：channels 可能为 0（上面已判过非 0）；数组只有 4 项，
	 *   channels > 4 时只统计总 min/max，不写分通道数组。
	 */
	{
		UInt32 pn = n < 1024 ? n : 1024;
		UInt32 k, ch;
		UInt32 per_ch = channels ? pn / channels : 0;
		unsigned nzc[4] = {0,0,0,0};
		int mnc[4] = {32767,32767,32767,32767};
		int mxc[4] = {-32768,-32768,-32768,-32768};
		int mn = 32767, mx = -32768;
		unsigned nz = 0;

		for (k = 0; k < pn; k++) {
			int32_t v = src[k];
			int32_t s24 = (v & 0x800000) ?
					     (int32_t)(v | ~0xFFFFFF) :
					     (int32_t)(v & 0xFFFFFF);
			int sv = s24 >> 8;

			if (sv < mn)
				mn = sv;
			if (sv > mx)
				mx = sv;
			if (s24 != 0)
				nz++;
			if (channels <= 4) {
				ch = k % channels;
				if (sv < mnc[ch])
					mnc[ch] = sv;
				if (sv > mxc[ch])
					mxc[ch] = sv;
				if (s24 != 0)
					nzc[ch]++;
			}
		}
		g_conv_live_first = firstSampleFrame;
		g_conv_live_num = numSampleFrames;
		g_conv_live_mn = mn;
		g_conv_live_mx = mx;
		g_conv_live_nz = pn ? (nz * 100 / pn) : 0;
		for (k = 0; k < 4; k++) {
			g_conv_live_cmn[k] = mnc[k];
			g_conv_live_cmx[k] = mxc[k];
			g_conv_live_cnz[k] = per_ch ? (nzc[k] * 100 / per_ch) : 0;
		}
	}

	/*
	 * 设备环实际样本格式（DAI link fixup 固定为 S24_4LE）：
	 *   32 位容器内低 24 位有效、bit23 为符号位，满幅 = 2^23。
	 * 此前按 s32（满幅 2^31）直接除 → 采集整体被压低 256 倍（-48dB），
	 * HAL 收到的采集信号只剩 -90dBFS 级 —— 麦克风"没声/极弱"根因。
	 * 24 位数据不得假定高 8 位已符号扩展：先显式符号扩展低 24 位。
	 */
	if (streamFormat->fBitDepth == 24) {
		for (i = 0; i < n; i++) {
			int32_t v = src[i];
			int32_t s24 = (v & 0x800000) ?
					     (int32_t)(v | ~0xFFFFFF) :
					     (int32_t)(v & 0xFFFFFF);

			dst[i] = (float)s24 * (1.0f / 8388608.0f);
		}
	} else if (streamFormat->fBitDepth == 32) {
		for (i = 0; i < n; i++)
			dst[i] = (float)src[i] * (1.0f / 2147483648.0f);
	} else {
		return kIOReturnUnsupported;
	}

	return kIOReturnSuccess;
}

IOReturn SOFAudioEngine::performAudioEngineStop()
{
	/*
	 * 关机阶段 workloop 与 IPC 锁可能已经不再被调度，任何同步等待都会
	 * 把电源关断流程挂住（表现为关机后指示灯常亮）。
	 */
	if (mShutdown) {
		quiesce();
		sof_info("engine stopped (shutdown path)");
		return kIOReturnSuccess;
	}

	/* stop the DSP pipeline and release the SDn stream it was using */
	if (mOutStarted) {
		(void)port_asoc_pcm_stop(SOF_STREAM_PLAYBACK);
		mOutStarted = false;
	}

	if (mInStarted) {
		(void)port_asoc_pcm_stop(SOF_STREAM_CAPTURE);
		mInStarted = false;
	}

	releaseStreams();

	sof_info("engine stopped");
	sof_eng_publish(this, "stopped", 0);
	return kIOReturnSuccess;
}

/*
 * IOAudio 音量/静音 -> ASoC kcontrol。
 *
 * 静音采用“记住电平、固件增益归零”的模型：音量变化始终先更新恢复值，
 * 只有未静音时才真正下发；解除静音时恢复。这样静音中拖动音量条不会把
 * 固件增益悄悄拉起来。
 */
IOReturn SOFAudioEngine::outputVolumeChanged(OSObject *target, IOAudioControl *control,
					     SInt32 oldValue, SInt32 newValue)
{
	SOFAudioEngine *engine = OSDynamicCast(SOFAudioEngine, target);

	SOF_UNUSED(engine);
	SOF_UNUSED(control);
	SOF_UNUSED(oldValue);

	if (newValue < 0)
		return kIOReturnBadArgument;

	g_out_vol_restore = (unsigned int)newValue;
	if (g_out_muted)
		return kIOReturnSuccess;

	return port_mixer_put_percent(SOF_OUT_VOL_CTL, g_out_vol_restore) < 0 ?
	       kIOReturnError : kIOReturnSuccess;
}

IOReturn SOFAudioEngine::outputMuteChanged(OSObject *target, IOAudioControl *control,
					   SInt32 oldValue, SInt32 newValue)
{
	SOFAudioEngine *engine = OSDynamicCast(SOFAudioEngine, target);

	SOF_UNUSED(engine);
	SOF_UNUSED(control);
	SOF_UNUSED(oldValue);

	g_out_muted = newValue != 0;

	return port_mixer_put_percent(SOF_OUT_VOL_CTL,
				      g_out_muted ? 0 : g_out_vol_restore) < 0 ?
	       kIOReturnError : kIOReturnSuccess;
}

IOReturn SOFAudioEngine::inputVolumeChanged(OSObject *target, IOAudioControl *control,
					    SInt32 oldValue, SInt32 newValue)
{
	SOFAudioEngine *engine = OSDynamicCast(SOFAudioEngine, target);

	SOF_UNUSED(engine);
	SOF_UNUSED(control);
	SOF_UNUSED(oldValue);

	if (newValue < 0)
		return kIOReturnBadArgument;

	g_in_vol_restore = (unsigned int)newValue;
	if (g_in_muted)
		return kIOReturnSuccess;

	return port_mixer_put_percent(SOF_IN_VOL_CTL, g_in_vol_restore) < 0 ?
	       kIOReturnError : kIOReturnSuccess;
}

IOReturn SOFAudioEngine::inputMuteChanged(OSObject *target, IOAudioControl *control,
					  SInt32 oldValue, SInt32 newValue)
{
	SOFAudioEngine *engine = OSDynamicCast(SOFAudioEngine, target);

	SOF_UNUSED(engine);
	SOF_UNUSED(control);
	SOF_UNUSED(oldValue);

	g_in_muted = newValue != 0;

	return port_mixer_put_percent(SOF_IN_VOL_CTL,
				      g_in_muted ? 0 : g_in_vol_restore) < 0 ?
	       kIOReturnError : kIOReturnSuccess;
}

/*
 * Bring-up aid: record how far initHardware got on the provider so the state
 * is visible through ioreg(8) even when the kernel log is not accessible.
 */
static void sof_stage(IOService *provider, const char *stage, int err)
{
	char buf[24];

	if (!provider)
		return;

	snprintf(buf, sizeof(buf), "%d", err);
	provider->setProperty("SOF-Stage", stage);
	provider->setProperty("SOF-Error", buf);
}

/* Boot progress + flight recorder, published on every probe outcome so a
 * successful (or retried) start cannot leave stale failure values behind. */
static void sof_publish_diag(IOService *provider)
{
	unsigned long filters = 0, threads = 0;
	char buf[80];

	snprintf(buf, sizeof(buf), "%d", port_boot_step);
	provider->setProperty("SOF-BootStep", buf);

	port_irq_stats(&filters, &threads);
	snprintf(buf, sizeof(buf), "seen=%lu hit=%lu thread=%lu",
		 g_irq_seen, filters, threads);
	provider->setProperty("SOF-Irq", buf);

	snprintf(buf, sizeof(buf), "%d", port_sof_fw_state());
	provider->setProperty("SOF-FwState", buf);
	provider->setProperty("SOF-Log", port_log_history());

	/* short entries (0 = newest) so a truncated paste still keeps the story */
	for (unsigned int i = 0; i < 120; i++) {
		snprintf(buf, sizeof(buf), "SOF-Log%u", i);
		provider->setProperty(buf, port_log_entry(i));
	}
}

/* ------------------------------------------------------------ device impl */

bool SOFAudioDevice::init(OSDictionary *dictionary)
{
	if (!IOAudioDevice::init(dictionary))
		return false;

	mTornDown = false;

	return true;
}

void SOFAudioDevice::free()
{
	teardown();

	IOAudioDevice::free();
}

int SOFAudioDevice::findInterruptIndex(IOService *provider, bool allowMSI)
{
	int source;
	int type;
	int pin = 0;
	int msg = 0;
	bool haveMsg = false;

	for (source = 0; provider->getInterruptType(source, &type) == kIOReturnSuccess;
	     source++) {
		if (type & kIOInterruptTypePCIMessaged) {
			if (!haveMsg) {
				haveMsg = true;
				msg = source;
			}
		} else {
			pin = source;
		}
	}

	return (haveMsg && allowMSI) ? msg : pin;
}

bool SOFAudioDevice::setupInterrupt(IOService *provider)
{
	mInterrupt = IOFilterInterruptEventSource::filterInterruptEventSource(this,
			(IOInterruptEventAction)&SOFAudioDevice::interruptAction,
			(IOFilterInterruptEventSource::Filter)&SOFAudioDevice::interruptFilter,
			provider, findInterruptIndex(provider, true));
	if (!mInterrupt) {
		sof_err("failed to create the interrupt event source");
		return false;
	}

	if (getWorkLoop()->addEventSource(mInterrupt) != kIOReturnSuccess) {
		sof_err("failed to attach the interrupt to the work loop");
		mInterrupt->release();
		mInterrupt = NULL;
		return false;
	}

	mInterrupt->enable();
	return true;
}

bool SOFAudioDevice::interruptFilter(OSObject *owner, IOFilterInterruptEventSource *src)
{
	SOFAudioDevice *dev = OSDynamicCast(SOFAudioDevice, owner);

	SOF_UNUSED(src);

	g_irq_seen++;

	if (!dev)
		return false;

	/*
	 * The whole interrupt story belongs to the ported SOF core: its
	 * request_threaded_irq() shim registered the filter/thread pair that
	 * the two dispatch calls below hand the interrupt to.  Until that
	 * registration the DSP interrupt is not armed anyway (bring-up runs
	 * in polled mode), so there is nothing for this glue to serve.
	 */
	if (port_irq_port_owned())
		return port_irq_filter_dispatch() != 0;

	return false;
}

void SOFAudioDevice::interruptAction(OSObject *owner, IOInterruptEventSource *src, int count)
{
	SOFAudioDevice *dev = OSDynamicCast(SOFAudioDevice, owner);

	SOF_UNUSED(src);
	SOF_UNUSED(count);

	if (!dev)
		return;

	if (port_irq_port_owned()) {
		port_irq_thread_dispatch();
		return;
	}
}

void SOFAudioDevice::timerAction(OSObject *owner, IOTimerEventSource *sender)
{
	SOFAudioDevice *dev = OSDynamicCast(SOFAudioDevice, owner);

	SOF_UNUSED(sender);

	if (dev && dev->mEngine) {
		bool running = dev->mEngine->getState() == kIOAudioEngineRunning;

		if (running)
			dev->mEngine->refreshTimestamp();

		dev->mEngine->publishPosition();

		/* only poll the position while a stream is actually running */
		dev->mTimer->setTimeoutMS(running ? 10 : 250);
	}
}

IOService *SOFAudioDevice::probe(IOService *provider, SInt32 *score)
{
	IOService *result = IOAudioDevice::probe(provider, score);
	IOPCIDevice *pci = OSDynamicCast(IOPCIDevice, provider);
	uint16_t vendor;
	uint16_t device;

	if (!result || !pci)
		return NULL;

	/*
	 * Intel SST/SOF audio controllers live on the HDAS/Audio DSP function
	 * of the PCH.  The personalities match by PCI class (see Info.plist),
	 * so verify the vendor here: only 0x8086 implements this class with
	 * the SOF firmware interface.
	 */
	vendor = pci->configRead16(kIOPCIConfigVendorID);
	if (vendor != 0x8086) {
		sof_info("ignoring non-Intel audio controller 0x%04x", vendor);
		return NULL;
	}
	device = pci->configRead16(kIOPCIConfigDeviceID);

	pci->setMemoryEnable(true);
	pci->setBusMasterEnable(true);

	sof_info("probing Intel SST audio 0x%04x:0x%04x", vendor, device);

	return result;
}

bool SOFAudioDevice::initHardware(IOService *provider)
{
	IOPCIDevice *pci = OSDynamicCast(IOPCIDevice, provider);
	int ret;

	if (!IOAudioDevice::initHardware(provider))
		return false;

	if (!pci) {
		sof_err("provider is not a PCI device");
		return false;
	}

	g_diag_sink = provider;

	sof_stage(provider, "probe", 0);

	/*
	 * "SOF-Firmware" 覆盖：OpenCore DeviceProperties 注入的属性落在
	 * PCI 设备（provider）上，Info.plist personality 属性落在本对象上，
	 * 两处都看。值为 kext 内嵌固件表（src/fw/sof_fw_registry.c）里的
	 * 镜像名；非法或表外名字被 port_fw_set_override() 拒绝并按默认
	 * 镜像继续（配置打错不应当毁掉音频）。
	 */
	{
		OSObject *val = provider->getProperty("SOF-Firmware");
		const char *fwname = NULL;
		char fwbuf[64];

		if (!val)
			val = getProperty("SOF-Firmware");
		if (val) {
			OSString *os = OSDynamicCast(OSString, val);

			if (os) {
				fwname = os->getCStringNoCopy();
			} else {
				OSData *od = OSDynamicCast(OSData, val);

				if (od && od->getLength() &&
				    od->getLength() < sizeof(fwbuf) &&
				    ((const char *)od->getBytesNoCopy())[od->getLength() - 1] == '\0') {
					strlcpy(fwbuf,
						(const char *)od->getBytesNoCopy(),
						sizeof(fwbuf));
					fwname = fwbuf;
				}
			}
		}
		if (fwname && fwname[0]) {
			int oret = port_fw_set_override(fwname);

			if (oret == 0)
				sof_info("fw: override active SOF-Firmware='%s'",
					 fwname);
			else
				sof_warn("fw: override rejected (%d) '%s' - using default",
					 oret, fwname);
		}
	}

	pci->enablePCIPowerManagement(kPCIPMCSPowerStateD0);
	pci->setMemoryEnable(true);
	pci->setBusMasterEnable(true);

	/*
	 * The interrupt event source must exist before the port boots: the
	 * ported core's request_threaded_irq() registers its handlers against
	 * it (port_irq_port_owned() flips once they are in).
	 */
	if (!setupInterrupt(provider)) {
		sof_stage(provider, "irq", -1);
		return false;
	}
	sof_stage(provider, "irq", 0);

	/*
	 * Full Linux probe chain: BAR mapping, DSP reset, firmware load and
	 * run, IPC init, machine selection from NHLT, ASoC card and codec
	 * registration.  Everything below the IOKit boundary happens inside
	 * the ported core; the host glue only observes the result.
	 */
	sof_stage(provider, "firmware", 0);
	ret = port_sof_boot(pci, getWorkLoop(), this, mInterrupt);
	if (ret < 0) {
		sof_err("firmware load failed (%d)", ret);
		sof_stage(provider, "firmware-failed", ret);
		{
			char dmabuf[64];

			snprintf(dmabuf, sizeof(dmabuf), "size=%lu code=%lu",
				 port_dma_fail_size, port_dma_fail_code);
			provider->setProperty("SOF-DmaFail", dmabuf);
		}
		sof_publish_diag(provider);
		return false;
	}
	sof_stage(provider, "firmware-ready", 0);

	/*
	 * 发布实际装载的固件镜像（SOF-FwFile）与生效的覆盖（SOF-FwOverride），
	 * ioreg 一眼即可核对"换固件"是否生效：
	 *   ioreg -p IOService -n SOFAudioDevice -l | grep SOF-Fw
	 */
	{
		const char *served = port_fw_served_name();
		const char *ovr = port_fw_override_name();

		provider->setProperty("SOF-FwFile",
				      served ? served : "(none)");
		if (ovr)
			provider->setProperty("SOF-FwOverride", ovr);
	}

	/*
	 * The codec (ES8336 on I2C2) was probed and configured inside the
	 * boot chain above by the ported ASoC codec driver; only its state
	 * is published here for diagnostics.
	 */
	{
		char ebuf[128];

		snprintf(ebuf, sizeof(ebuf), "present=%d %s",
			 sof_es8336_present(), sof_es8336_status());
		provider->setProperty("SOF-Es8336", ebuf);
		if (!sof_es8336_present())
			sof_warn("ES8336: %s", sof_es8336_status());

		{
			char rbuf[256];

			sof_es8336_dump(rbuf, sizeof(rbuf));
			provider->setProperty("SOF-Es8336Regs", rbuf);
		}
	}

	setDeviceName("Intel SST Audio");
	setDeviceShortName("SOFAudio");
	setManufacturerName("Intel");
	/*
	 * 声明成内置设备：系统设置会把它归到“内置扬声器/麦克风”，
	 * 也才会按普通输出设备显示音量控制。
	 */
	setDeviceTransportType(kIOAudioDeviceTransportTypeBuiltIn);
	setDeviceModelName("Intel Smart Sound Technology Audio");

	mEngine = new SOFAudioEngine;
	if (!mEngine || !mEngine->initWithDevice(this)) {
		sof_err("failed to create the audio engine");
		if (mEngine) {
			mEngine->release();
			mEngine = NULL;
		}
		return false;
	}

	if (activateAudioEngine(mEngine, true) != kIOReturnSuccess) {
		sof_err("failed to activate the audio engine");
		sof_stage(provider, "engine", -1);
		mEngine->release();
		mEngine = NULL;
		return false;
	}

	/* keep timestamps fresh even if the firmware sends no notifications */
	mTimer = IOTimerEventSource::timerEventSource(this,
			(IOTimerEventSource::Action)&SOFAudioDevice::timerAction);
	if (mTimer && getWorkLoop()->addEventSource(mTimer) == kIOReturnSuccess)
		mTimer->setTimeoutMS(10);

	provider->setProperty("SOF-FwVersion", "ADL-P IPC3");
	sof_publish_diag(provider);
	sof_stage(provider, "ready", 0);

	sof_info("Intel SST audio device ready");
	return true;
}

void SOFAudioDevice::teardown()
{
	if (mTornDown)
		return;
	mTornDown = true;

	/*
	 * Stop interrupt delivery first: once the port unbinds its callbacks an
	 * arriving interrupt would have nowhere to go.
	 */
	if (mInterrupt)
		mInterrupt->disable();

	/*
	 * The position timer polls the DSP state, so it must be gone before
	 * the firmware is torn down.
	 */
	if (mTimer) {
		mTimer->cancelTimeout();
		if (getWorkLoop())
			getWorkLoop()->removeEventSource(mTimer);
		mTimer->release();
		mTimer = NULL;
	}

	/*
	 * Park every SDn engine before the DSP goes away: a start that failed
	 * after the DMA had been kicked would otherwise leave a running engine
	 * behind while hda_dsp_remove() resets the controller.
	 */
	if (mEngine)
		mEngine->quiesce();

	/*
	 * The ported SOF core owns its BAR maps, interrupt routing and the
	 * running DSP.  It must be the last user of the hardware: the DSP
	 * power well has to be released before the controller is parked in
	 * reset, otherwise the machine cannot power off cleanly.
	 */
	port_sof_teardown();

	/* release the codec's I2C2 provider before the kext unloads */
	sof_es8336_free();

	if (mInterrupt) {
		mInterrupt->disable();
		if (getWorkLoop())
			getWorkLoop()->removeEventSource(mInterrupt);
		mInterrupt->release();
		mInterrupt = NULL;
	}
}

void SOFAudioDevice::stop(IOService *provider)
{
	/*
	 * 先标记关机/卸载：引擎停止时走只碰寄存器、不等待 IPC 的路径，
	 * 否则电源关断会卡在固件回复或 IPC 锁上。
	 */
	if (mEngine)
		mEngine->mShutdown = true;

	/*
	 * Let the family deactivate the engine first: it stops any running
	 * stream, so no audio callback can observe a torn down DSP.
	 */
	IOAudioDevice::stop(provider);

	if (mEngine) {
		mEngine->release();
		mEngine = NULL;
	}

	teardown();
}
