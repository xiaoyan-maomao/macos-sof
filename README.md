# SOF for macOS — Linux SOF 驱动的 macOS (IOAudioFamily) 移植

> English version: [README_EN.md](README_EN.md)

> ⚠️ **适用范围：目前只针对这一台机器。**
> 本工程是为一台设备（开发者的 Huawei MateBook 14 2022，下表）专门打造并验证的：
> 固件、拓扑、I2C 总线与地址、功放/MCLK 的 GPIO 引脚、ACPI/SBRG 地址、NHLT 机器选择，
> 全部按**本机**的 DSDT/NHLT 硬编码或推导而来，换一台机器（哪怕是同型号的另一台）
> 都不保证可用。正在朝"多机器"方向努力（见文末路线图），在完成 ACPI/硬件信息的
> 运行时枚举之前，请把它当作 single-device 驱动看待。

在 macOS（OpenCore 引导的黑苹果环境）上，把 **Linux Sound Open Firmware (SOF) 驱动栈**
原样移植成一个 IOAudioFamily 内核扩展 `sof.kext`，使 Intel ADL-P 平台的
DSP（cAVS 2.5）+ ES8336 编解码器 + 板载 DMIC 麦克风阵列完整工作。

- **本机（唯一支持目标）**：Huawei MateBook 14 2022（12 代酷睿 i5-1240P，BIOS/ACPI 原厂表）
- **音频控制器**：Intel Alder Lake-P HDA/DSP，PCI `8086:51c8`（class 04-01，DSP 已启用）
- **编解码器**：Everest ES8336，挂在 I2C2（`8086:51ea`）0x10，ACPI HID `ESSX8336`
- **播放链**：PCM0P → PGA1.0 → SSP0.OUT（I2S 24/32-bit @48 kHz）→ ES8336 → 双扬声器
- **采集链**：DMIC0（PDM0+PDM1，4 声道）→ EQIIR → Dmic0(PGA) → PCM1C → 主机
- **固件**：SOF v2.2.6 整套 IPC3 平台镜像（10 张 .ri）+ `sof-adl-es8336-dmic4ch-ssp0.tplg`
  内嵌进 kext；默认用 `sof-adl.ri`，可用 `SOF-Firmware` 属性在启动时换用
  任意一张内嵌镜像（见下文"更换固件"）

## 哪些地方"绑死"了本机

移植自 Linux 的驱动逻辑（ASoC/SOF/codec/IOAudio）本身是通用的；不通用的、
目前按本机硬编码的有：

| 绑定点 | 本机取值 | 来源 |
| --- | --- | --- |
| PCI 匹配 ID | `8086:51c8` 等（Info.plist） | Info.plist |
| ES8336 I2C | I2C2 = PCI `8086:51ea`，地址 0x10，HID `ESSX8336` | DSDT `\_SB.PC00.I2C2.ESSX` |
| 固件 | ~~单张硬编码~~ **已可更换**：内嵌 v2.2.6 全部 10 张 IPC3 `.ri` + 5 条官方别名，`SOF-Firmware` 属性可换 | sof-bin-v2.2.6 intel-signed |
| 拓扑 | `sof-adl-es8336-dmic4ch-ssp0.tplg`（内嵌、唯一） | 本机 NHLT/拓扑选型 |
| 功放使能 GPIO | GPP_D1（speakers-enable，active-low）；GPP_D2 为 headphone-enable | DSDT ESSX `_CRS` GpioIo #0/#1 |
| MCLK 引脚 | GPP_D19（I2S_MCLK1_OUT，BIOS 锁，需解锁 + native2） | DSDT GNUM 推导 |
| GPIO 社区基址 SBRG | 从 PNVA 位流手工解出 `0x74932018+0x9c` | DSDT PNVA |
| 机器选择 | `sof-essx8336`（DMI shim 恒不匹配，quirk=仅 DMIC） | mach_params/内核 DMI shim |
| 采样率 | 仅 48 kHz（SSP/MCLK 按此配置） | 拓扑 + hw_params 拒绝其余 |

多机器化的方向：把这些信息从 ACPI/NHLT 在运行时枚举（GPIO 映射、SBRG、
MCLK pad、codec HID/地址、拓扑选型）。固件已先一步改为"内嵌全平台镜像 +
按请求名分发 + 属性可换"（见下节），不再绑死单一镜像。

## 更换固件（SOF-Firmware 属性）

kext 内嵌 SOF v2.2.6 intel-signed 的全部 10 张 IPC3 平台镜像
（src/fw/sof_fw_*.c 由 tools/embed_fw.py 生成，tools/verify_embed_fw.py
逐字节校验），注册表见 src/fw/sof_fw_registry.c：

| 镜像 | 平台 |
| --- | --- |
| `sof-adl.ri`（默认） | ADL-P |
| `sof-adl-n.ri` | ADL-N |
| `sof-adl-s.ri` | ADL-S |
| `sof-apl.ri` | APL |
| `sof-cnl.ri` | CNL |
| `sof-ehl.ri` | EHL |
| `sof-icl.ri` | ICL |
| `sof-jsl.ri` | JSL |
| `sof-tgl.ri` | TGL |
| `sof-tgl-h.ri` | TGL-H |
| 别名：`sof-cfl/cml.ri`→cnl，`sof-glk.ri`→apl，`sof-rpl.ri`→adl，`sof-rpl-s.ri`→adl-s | 同镜像 |

设置 OpenCore **DeviceProperties**（音频 PCI 设备，如
`PciRoot(0x0)/Pci(0x1F,0x3)`）的字符串属性 `SOF-Firmware` =
上表任一文件名，即可在不重编译的情况下让 probe 用该镜像替代请求到的
那张（换回来删掉该属性即可）。驱动校验：名字必须严格在表内（否则拒绝
并按默认继续，不会静默换错）；生效后 IORegistry 可见：

- `SOF-FwOverride`：当前生效的覆盖名
- `SOF-FwFile`：实际装载的固件镜像名
- SOF-Log 里 `fw: serving ... for request 'intel/sof/sof-adl.ri'` 一行可核对

```xml
<!-- config.plist 示例（DeviceProperties -> Add） -->
<key>PciRoot(0x0)/Pci(0x1F,0x3)</key>
<dict>
    <key>SOF-Firmware</key>
    <string>sof-tgl.ri</string>
</dict>
```

注意：换镜像只解决"固件装载"这一层；目标平台的 chip_info/desc/机器驱动/
拓扑（第 2-4 步）尚未通用化前，换非 ADL 的镜像预期会在 fw_ready/机器
匹配处失败——这正是用来验证"固件层可更换"的实验。

## 目录结构

```
sof.kext 工程（本目录）
├── sof.xcodeproj               Xcode 工程（~200 个源文件，见 pbxproj Sources）
└── sof/
    ├── Info.plist              IOPCIDevice personality：匹配 8086:51c8 等
    ├── src/
    │   ├── audio/sof_audio.cpp SOFAudioDevice/Engine：IOAudio 粘合层（引擎、
    │   │                       时戳、格式转换、音量/静音桥、ioreg 诊断发布）
    │   ├── ioa/                IOAudioFamily 源码拷贝（插桩版）
    │   ├── port/               Linux→macOS 垫片：PCI/DMA、ACPI、regmap、
    │   │                       GPIO(pinctrl 直写 GPP_D1/D2)、pcm/ucm 桩
    │   ├── kernel/sof_iokit.cpp IOKit 边界：物理连续 DMA、I2C（VoodooI2C
    │   │                       nub callPlatformFunction）、ES8336 寄存器转储
    │   └── fw/                 内嵌固件注册表（10 张 .ri + 别名 + ES8336 拓扑；sof_fw_embed.h 为带长度声明）
    ├── alsa/                   Linux sound/soc/sof 原版（ipc3/pcm/topology/…）
    ├── asoc/                   Linux ASoC core 原版（soc-core/dapm/pcm/…）
    │   └── intel/boards/sof_es8336.c   机器驱动原版
    ├── codecs/                 Linux sound/soc/codecs 原版（实际用 es8316.c
    │                           —— ES8336 与 ES8316 同族兼容）
    └── include/port/           Linux 头文件 shim（dmi/regmap/gpiod/…）

仓库根目录（../）
├── IOAUDIO_CONTRACT.md         IOAudioFamily 契约精读 + 历史坑（panic 复盘）
├── IPC3_DATAFLOW_UNDERSTANDING.md  IPC3/拓扑装载/数据面工作原理
├── VOODOOHDA_STUDY.md          VoodooHDA 的 takeTimeStamp 等参照实现
├── tools/                      sof-logger（固件日志解码）+ trace 解析脚本
├── sof-bin-2026.09.2/          SOF 固件/拓扑/ldc 发布包（本机 firmware 来源）
├── sof-2.15.1/、linux-v6.14/、linux-v7.3/   Linux 参考源码树
├── acpi/                       本机 ACPI 表反汇编（DSDT/NHLT…，GPIO/I2C 依据）
├── VoodooI2C-master/ 等        ES8336 所依赖的 I2C kext 参考源码
└── collect_sof_linux.sh、sof_diag.txt    Ubuntu 实机对照采集脚本与快照
```

## 构建与安装

依赖：Xcode（macOS 15.6 SDK）、EFI 分区已挂载、OpenCore 已配好
VoodooI2C 系列 kext（ES8336 的 I2C 访问走 `VoodooI2CTransfer`
callPlatformFunction，无需链接、无需先于本 kext 加载）。

```sh
# 编译
cd /path/to/SOF/sof
xcodebuild -configuration Release -target sof build

# 部署到 OpenCore 的 Kexts 目录（EFI 卷已挂载时）
SRC=build/Release/sof.kext
DST=/Volumes/EFI/EFI/OC/Kexts/sof.kext
shasum -a 256 "$SRC/Contents/MacOS/sof" | cut -c1-16   # 记下哈希
ditto "$SRC" "$DST"                                     # rm 常被拒，ditto 可覆盖
shasum -a 256 "$DST/Contents/MacOS/sof" | cut -c1-16    # 两次一致 = 部署成功
```

重启后生效。kext 匹配 `IOPCIDevice` 的 `8086:51c8` 等多个 ADL 音频设备 ID，
`IOClass=SOFAudioDevice`，bundle id `top.resderx.kext.sof`。

## 运行时诊断（ioreg 属性）

kext 把全部状态发布在 IORegistry，`ioreg -l -w0 -p IOService -n SOFAudioEngine`
即可取证，不需要内核日志：

| 属性 | 内容 |
| --- | --- |
| `SOF-BootStep` / `SOF-Error` | 引导进度阶段码 / 最近错误码 |
| `SOF-FwFile` / `SOF-FwOverride` | 实际装载的固件镜像 / 生效的 SOF-Firmware 覆盖 |
| `SOF-FwState` | 固件状态字 |
| `SOF-Irq` | 中断过滤器/线程计数 |
| `SOF-Fmt` | 当前播放格式（Hz/位深/声道） |
| `SOF-StartSteps` | 引擎启动步骤（含 capture 是否启动） |
| `SOF-EngMsg` / `SOF-EngResult` | 最近一次引擎命令与结果 |
| `SOF-Pos` | 10ms 心跳快照（见下） |
| `SOF-IpcParams` | 最近一次 PCM_PARAMS IPC（dir/comp_id/页表/buf/tag/period） |
| `SOF-Bind` | FE↔BE 绑定快照（caps/widget/comp_id） |
| `SOF-Es8336` / `SOF-Es8336Regs` | codec 在位状态 / 全寄存器读回（0x00…0x45） |
| `SOF-Log`、`SOF-Log0..119` | port_log 环形历史（0=最新） |
| `SOF-FwTrace0..7` | 固件 DMA-trace 环 64KB 的 8 块 hex 转储 |

`SOF-Pos` 字段速查：`out/in`=累计字节，`lrate/crate`=播放/采集 DMA 速率（B/s，
线速 384000 / 768000），`lpib/dpib`=HDA 流指针，`pp`=PPCTL，`cf..cnz%`=clip 输出
内容探针，`icf..icnz%`=采集环内容探针（总量纲 s16），`ich0..3`=采集分通道
min/max/非零%，`pio/reg/outok/outiso…`=UserClient IO 统计。

## 固件日志 / trace 解码

- 固件字典 + dma-trace：`tools/sof_trace_parse.py`（输入 = ioreg 的
  `SOF-FwTrace*` + `sof-bin-2026.09.2/sof/sof-adl.ldc`）；标准解码器
  `tools/logger/sof-logger`。
- 本机固件为 SOF v2.2.6：ldc 字典条目头 24B 后，文件名/文本按
  `align4(24+fnl+tl)` 步进（脚本内已处理）。固件时间基 = 38.4 MHz tick。
- 字典只有 INFO(3)/ERR(1) 级条目（无 TRACEV）：`dai_dbg` 类日志不存在，
  "没看到某条 debug 日志"不等于"没执行"。

## 已验证的问题与修复
- **IOAudioFamily 时戳契约**：`fLastLoopTime` 必须是"绕回那一刻"的时间戳、
  `port_asoc_pcm_position` 是累计字节而非环内 LPIB —— 两者错用导致 HAL
  loopCount 全部 `IsoTooOld`、clip 冻结（输出无声的终极根因之一）。
- **convertInputSamples 目的地契约**：dest 必须"从 0 线性填"，且输入环几何
  必须与 `numSampleFramesPerBuffer` 一致 —— 否则内核内存写越界（panic 三连）。
- **采集格式是 S24_4LE**：PCM1C 被 DAI-link fixup 定为"32 位容器低 24 位有效"，
  按 S32 缩放会整体 -48dB；输入流声明/转换/`performFormatChange` 已统一为 24/32。
- **多声道 kcontrol**：`k->count` 是"元素份数(1)"不是通道数，用它在
  `port_mixer_put_percent` 里钳通道会把 PGA1.0 右声道、Dmic0 ch1..3 全部置 0
  （单扬声器 + 单通道麦克风的根因）；现按 `info` 回调的真实通道数整组下发。
- **DMIC unmute ramp**：由固件 `dmic_work` LL 任务每 1ms 推进 200ms 正常完成；
  `dmic_irq_handler` 只报 overrun，不推进 ramp。

## 已知待办 / 多机器路线图

- [x] **固件可更换（已完成 2026-12-27）**：内嵌 v2.2.6 全部 IPC3 平台镜像，
      按请求名分发，`SOF-Firmware` 属性可换；`SOF-FwFile` 可核验
- [ ] **多机器支持（进行中）**：GPIO 映射、SBRG、MCLK pad、codec HID/I2C 地址、
      拓扑选择改为运行时从 ACPI/NHLT 枚举；去掉本机硬编码（余下三步：
      Codec 多化 → TPLG 多化 → ACPI 运行时枚举）
- [ ] SSP BCLK=2.4MHz（50 bit/帧）与标准 48k I2S 的核对
- [ ] 耳机插拔（ES8336 GPIO3 jack detect）与 Headphone 路径
- [ ] 移除 convert/clip 内容探针（`g_conv_live_*` / `g_clip_live_*`）
- [ ] DMIC 4 路通道与固件音量/开关的通道映射核对

