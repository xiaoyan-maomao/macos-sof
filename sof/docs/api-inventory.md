# SOF kext API 清查（api-inventory.md）

本文件梳理 `src/audio/sof_audio.cpp`（Core Audio 接入层，唯一保留的宿主
glue）实际调用的 IOKit/IOAudio API，以及移植核心（`src/port/`）对外暴露的
SOF shim API。逐项给出职责、输入参数、返回值/预期结果。上游版本对照见文末。

## 0. 版本与来源对照

| 组件 | 来源 | 版本 |
|---|---|---|
| SOF/ASoC 核心与 codec | `linux-v7.3/sound/`（逐字拷贝） | Linux 7.3 上游 |
| NHLT 解析 | `linux-v7.3/sound/hda/core/intel-nhlt.c` | 同上 |
| 拓扑/固件 | `sof-bin-v2.2.6`（内嵌于 `src/fw/`） | 2.2.6 |
| IOAudioFamily 内嵌 | VoodooHDA-3.7.1-alpha 拷贝至 `src/ioa/` | macOS IOAudioFamily |
| ACPI 表读取 | 本移植 `src/port/port_acpi_tables.cpp`（弱导入 ACPICA `AcpiGetTable`） | Apple BootKC 内嵌 ACPICA |
| Intel 参考文档 | Intel SST/SOF 官方仓库文档（sof-project） | — |

## 1. Core Audio / IOKit 层（glue 实际使用）

### 1.1 SOFAudioDevice : IOAudioDevice（src/audio/sof_audio.cpp:206）

| 重载点 | 职责 | 输入 | 返回/预期 |
|---|---|---|---|
| `init(OSDictionary*)` | kext 元信息初始化；设置 device name/model/manufacturer | plist 注入的 personality 字典 | true |
| `probe(IOService*, SInt32*)` | PCI 0x8086 vendor 校验（非 Intel 拒载）；返回 self 参与匹配 | provider=IOPCIDevice, score | self / NULL |
| `initHardware(IOService*)` | D0 上电 → setupInterrupt → `port_sof_boot()` → ES8336 诊断发布 → 创建引擎/控件 | provider | true=加载成功 |
| `stop(IOService*)` | 遥测属性清理 | provider | — |
| `free()` | 释放控件/引擎引用 | — | — |

### 1.2 SOFAudioEngine : IOAudioEngine（src/audio/sof_audio.cpp:134）

| 重载点 | 职责 | 输入 | 返回/预期 |
|---|---|---|---|
| `initHardware(IOService*)` | 建双流（播放 S16 2ch 48k + 采集）、设置 buffer/rate/latency | provider | true |
| `performFormatChange` | 流格式切换（仅接受已声明格式） | stream, format | kIOReturnSuccess/Unsupported |
| `performAudioEngineStart/Stop` | 通知移植层启停 DMA（port 层 IPC trigger） | — | kIOReturnSuccess |
| `getCurrentSampleFrame()` | 从移植层读取 DSP 环形位置（LPIB 等价） | — | 0..numSampleFrames |
| `clipOutputSamples` | 混音后拷贝到 DMA 环（S16 立体声交织） | mixBuf, sampleBuf, count, ch | kIOReturnSuccess |
| `convertInputSamples` | 采集环到 IOAudio 缓冲的直拷 | sampleBuf, destBuf, count, ch | kIOReturnSuccess |

### 1.3 使用的 IOAudio 工厂/回调（含 src/ioa 内嵌头文件）

| API | 职责 | 参数 | 返回 |
|---|---|---|---|
| `IOAudioLevelControl::createVolumeControl` | 音量控件；put/get 回调桥到 `port_mixer_put_percent` | initialValue,min,max,dbValue,dbMin,dbMax,ch,subunit,ctrlID,handler | IOAudioControl* |
| `IOAudioToggleControl::createMuteControl` | 静音控件；put 回调"记住电平+增益归零"状态机 | initialValue,ch,subunit,ctrlID,handler | IOAudioControl* |
| `IOAudioSelectorControl::createOutputSelector/createInputSelector` | 输出/输入端口选择（Speaker/Headphone/Mic） | 初始值,ch,subunit,ctrlID | IOAudioControl* |
| `IOAudioControl::IntValueChangeHandler` | 控件值变化回调签名 `(handler, target, ctrl, oldValue, newValue)` | — | void |
| `IOAudioEngine::addAudioStream` | 引擎挂流 | IOAudioStream*, direction | void |
| `IOAudioEngine::activateAudioEngine`（device 侧） | 引擎注册进设备 | engine | IOReturn |
| `IOAudioEngine::setSampleRate/setNumSampleFramesPerBuffer/setNumChannels/setSampleLatency` | 引擎参数 | 各类型 | void |
| `IOAudioStream::addAudioFormat` | 声明流能力 | format 结构 | void |
| `IOAudioDevice::addDefaultAudioControls` | 控件挂到引擎/流 | engine | void |

### 1.4 中断与定时

| API | 职责 | 参数 | 返回 |
|---|---|---|---|
| `IOFilterInterruptEventSource::filterInterruptEventSource(owner, filter, action, provider)` | 中断源创建；IOAudio 持有 ownership | owner, Filter(static), Action(static), IOPCIDevice | IOFilterInterruptEventSource* / NULL |
| 静态 Filter | `port_irq_port_owned()` 翻转后委托 `port_irq_filter_dispatch()`；启动期轮询模式恒 false | owner, src | bool（true=已消费） |
| 静态 Action | `port_irq_thread_dispatch()`（workloop 上下文） | owner, src | void |
| `IOWorkLoop::addEventSource/removeEventSource` | 中断源挂卸 | eventSource | IOReturn |
| `IOTimerEventSource` | 启动期轮询定时器（filter 返回 false 模式下驱动主循环） | owner, action | 源对象 |

### 1.5 PCI 与内存（属"直接操作硬件"豁免，IOKit 实现）

| API | 职责 | 参数 | 返回 |
|---|---|---|---|
| `IOPCIDevice::setMemoryEnable/configRead16` | BAR 解码使能、设备/vendor 读取 | offset | 值/IOReturn |
| `IOPCIDevice::mapMemory/kIOMapInhibitCache` | BAR0(HDA 16KB)/BAR4(DSP 1MB) 映射 | index | IOMemoryMap* |
| `IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task, kIOMemoryPhysicallyContiguous, size, 0xffffffff)` | 32 位物理连续 DMA 环分配（DSP 页表硬约束） | task,opts,size,mask | MD / NULL |
| `IOMemoryDescriptor::withPhysicalAddress(addr,len,kIODirectionIn|kIOMemoryMapperNone)` | ACPI 表物理扫描映射（port_acpi_tables.cpp） | phys,len,opts | MD / NULL |
| `IOLock/IOSleep/IODelay` | 锁与延时 | — | — |

## 2. SOF 移植层 shim API（src/port/，C 接口）

### 2.1 生命周期与引导

| API | 职责 | 参数 | 返回 |
|---|---|---|---|
| `port_sof_boot(pci_dev, workloop, owner, interrupt_event)` | 完整 Linux probe 链等价：PCI 探测→DSP 加载（内嵌固件）→hda 初始化→machine/card 注册 | pci_dev*, IOWorkLoop*, owner(IOService*), IOEventSource* | 0 成功；负 errno |
| `port_sof_teardown(void)` | 上游 remove 链等价（注销 card、释放 IRQ/DMA） | — | — |
| `port_codec_bringup(void)` | 手工 i2c driver probe（port_asoc_stubs.c:683） | — | 0；负 errno |
| `port_codec_client_dev(void)` | 取 codec client 的 device | — | struct device* |
| `port_get_owner(void)` | glue 的 IOService*（I2C open 归属） | — | void* |

### 2.2 日志与内存

| API | 职责 | 参数 | 返回 |
|---|---|---|---|
| `port_log(fmt, ...)` | 环形日志（`port_log_history()` 取回，IORegistry 发布） | printf 风格 | void |
| `port_kzalloc/kmalloc/kcalloc/kmemdup/port_kfree` | 内核堆（kalloc 语义） | size/flags | ptr / NULL（必须判空） |
| `port_vzalloc` | 大块虚拟连续内存 | size | ptr / NULL |
| `port_devm_kzalloc/kcalloc` | devres 语义（kext 生命周期内不回收） | dev,size,flags | ptr / NULL |
| `sof_dma_alloc(buf, size)` | 32 位物理连续 DMA 环（port_host.h） | sof_dma_buf_t*, bytes | 0 / -ENOMEM/-EINVAL |

### 2.3 PCI / MMIO

| API | 职责 | 参数 | 返回 |
|---|---|---|---|
| `port_pci_read/write_config_{byte,word,dword}` | PCI 配置空间 | pci_dev*, off, val | 0 / 负 errno |
| `port_pci_ioremap_bar(pci_dev, idx)` | BAR 映射 | pci_dev*, bar 序号 | 虚拟地址 / NULL |
| `port_pci_iounmap / iounmap_all` | 映射释放 | pci_dev*, addr | void |
| `port_pci_alloc_irq_vectors / free_irq_vectors` | MSI/MSI-X 计数（本机固定 1） | pci_dev*, ... | 向量数 |
| `port_phys_ioremap / phys_unmap` | 物理地址映射（regmap MMIO 等） | phys, len | addr / NULL |

### 2.4 中断 / 工作项 / 完成量

| API | 职责 | 参数 | 返回 |
|---|---|---|---|
| `port_request_threaded_irq(irq, handler, thread_fn, flags, name, dev_id)` | 经 IOFilterInterruptEventSource 委托注册 | 同 Linux | 0 / -EBUSY |
| `port_free_irq(irq, dev_id)` | 注销 | — | void |
| `port_irq_port_owned(void)` | filter 静态函数用：事件源是否属于本驱动 | — | 0/1 |
| `port_irq_filter_dispatch(void)` | filter 上下文硬中断处理（SOF irqthread 核心） | — | 0=未处理 |
| `port_irq_thread_dispatch(void)` | workloop 上下文二次处理 | — | void |
| `port_schedule_work(work, delay_ms)` | work_struct 投递（port_compat.cpp） | work*, 延时 | 0 |
| `port_cancel_work_sync(work)` | 同步取消 | work* | bool |
| `port_init_completion/complete/...` | completion 语义 | completion* | — |

### 2.5 I2C / regmap（多 codec 通用）

| API | 职责 | 参数 | 返回 |
|---|---|---|---|
| `port_i2c_reg_read(addr, reg_bytes, val_bytes, reg, &val)` | DesignWare I2C2 通用寄存器读（大端组帧=上游 regmap-i2c） | 7 位地址, 1-2, 1-2, reg, 出参 | 0 / -EIO/-EINVAL/-ETIMEDOUT |
| `port_i2c_reg_write(addr, reg_bytes, val_bytes, reg, val)` | 同上写 | 同上 | 0 / 负 errno |
| `devm_regmap_init_i2c(client, cfg)` | regmap 创建（cfg 位宽校验） | i2c_client*, regmap_config* | regmap* / NULL |
| `regmap_read/write/update_bits/bulk_*/multi_reg_write/write_bits` | 寄存器访问族（见 include/port/linux/regmap.h） | 见头文件 | 0 / 负 errno |
| `regcache_{sync,sync_region,mark_dirty,cache_only,cache_bypass,drop_region}` | 缓存控制（本层无软件缓存，语义 no-op） | — | 0 |
| `regmap_reinit_cache(map, cfg)` | 替换 config 引用（位宽生效） | — | 0 / -EINVAL |
| `regmap_get_device(map)` | 归属 device | map | struct device* |
| `i2c_add_driver / port_i2c_driver()` | driver 注册/取回（仅存指针，probe 由 port_codec_bringup 手工触发） | i2c_driver* | 0 / driver* |
| `port_es_codec_read/write(reg, &val)` | ES8316 专用诊断路径（固定 0x10，8/8 位） | reg, val | 0 / 负 errno |

### 2.6 ACPI 固件表（port_acpi_tables.cpp）

| API | 职责 | 参数 | 返回 |
|---|---|---|---|
| `acpi_get_table(sig, instance, &out)` | NHLT 等固件表获取：路径1 弱导入 ACPICA `AcpiGetTable`（持久缓存，put no-op）；路径2 RSDP 物理扫描（0xE0000-0xFFFFF + EBDA）→ XSDT/RSDT 遍历 + 校验和 → 私有拷贝（put 释放） | 签名4B, 实例, 出参 | AE_OK / AE_ERROR |
| `acpi_put_table(table)` | 配对释放（登记表区分 owned/ACPICA 两类，防误释放/野指针） | table | void |

### 2.7 kcontrol 音量桥（IOAudio ↔ ASoC）

| API | 职责 | 参数 | 返回 |
|---|---|---|---|
| `port_mixer_put_percent(name, percent)` | 按名字在已注册 ASoC card 上找 kcontrol，经 info() 查范围后按百分比下发 put()；所有通道同值 | 控件名（如 "Master Playback Volume"）, 0-100 | 0 / -ENODEV/-ENOENT/负 errno |
| `port_mixer_get_percent(name, &percent)` | 反读当前值（静音保存用） | 同上 | 0 / 负 errno |

固定映射：播放=`"Master Playback Volume"`（SOF 固件 PGA，IPC 增益）；
采集=`"PCM 0 Capture Volume"`（DMIC 路径）。codec 寄存器 100% 由上游
ASoC es8316.c 持有，glue 零寄存器写入。

### 2.8 ES8336 诊断（port_host.h）

| API | 职责 | 返回 |
|---|---|---|
| `sof_es8336_init(client)` | I2C2 控制器映射 + codec ACK 自检（不编程寄存器） | 0 / 负 errno |
| `sof_es8336_present(void)` | init 成功与否 | 0/1 |
| `sof_es8336_status(void)` | 一行状态串 | const char* |
| `sof_es8336_dump(buf, size)` | 模拟通路关键寄存器回读（IORegistry 发布） | void |
| `sof_es8336_free(void)` | 释放 I2C 映射/PCI 归属 | void |

## 3. 上游文件映射（src/port/ → linux-v7.3/sound/）

| 移植文件 | 上游 |
|---|---|
| `port/sof/**` | `sound/soc/sof/**`（含 intel/hda.c 等） |
| `port/alsa/**` | `sound/soc/sof/alsa/**` 等 |
| `port/asoc/soc-*.c` | `sound/soc/soc-*.c` |
| `port/asoc/es8316.c/h` | `sound/soc/codecs/es8316.c/h`（diff=0） |
| `port/asoc/soc-acpi-intel-adl-match.c` | `sound/soc/intel/common/soc-acpi-intel-adl-match.c` |
| `port/codecs -> ../../codecs/`（pbxproj 组引用顶层 codecs/） | `sound/soc/codecs/`（17 个策展文件） |
| `port/intel-nhlt.c` | `sound/hda/core/intel-nhlt.c`（+边界防护） |
| `include/port/sound/intel-nhlt.h` | `include/sound/intel-nhlt.h` |
| `src/ioa/**` | VoodooHDA-3.7.1-alpha 内嵌 IOAudioFamily |

## 4. 已知边界（运行时行为）

1. `i2c_get_match_data` 无 ACPI HID 匹配能力，返回 NULL 时驱动按上游约定
   probe 失败——不猜测芯片型号（防配错时钟）。
2. clock provider（da7219 wclk/bclk）注册成功但消费侧 no-op：时钟树"存在"
   而不"工作"。
3. regcache 全族为 no-op（无软件缓存），`cache_only` 不拦截写。
4. NHLT 读取失败时 `hda_machine_select` 保持空 mask，固件/拓扑请求显式
   失败（不再回落硬编码配置）。
