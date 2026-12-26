# SOF for macOS — Port of the Linux SOF driver stack to macOS (IOAudioFamily)

> 中文版：[README.md](README.md)

> ⚠️ **Scope: this driver currently targets ONE specific machine only.**
> It was built for and validated on a single laptop — the developer's
> Huawei MateBook 14 2022 (listed below). The firmware, topology, I2C bus and
> address, amplifier/MCLK GPIO pins, ACPI/SBRG addresses and the NHLT machine
> selection are all hard-coded or hand-derived from **this machine's** DSDT/NHLT.
> Another machine — even another unit of the same model — is not guaranteed to
> work. Multi-machine support is a work in progress (see the roadmap at the
> bottom); until ACPI/hardware info is enumerated at runtime, treat this as a
> single-device driver.

On macOS (an OpenCore-booted hackintosh), this project ports the **Linux Sound
Open Firmware (SOF) driver stack** nearly verbatim into an IOAudioFamily kernel
extension, `sof.kext`, so that on the Intel ADL-P platform the DSP (cAVS 2.5) +
ES8336 codec + onboard DMIC microphone array work end to end.

- **This machine (only supported target)**: Huawei MateBook 14 2022
  (12th-gen Core i5-1240P, stock BIOS/ACPI tables)
- **Audio controller**: Intel Alder Lake-P HDA/DSP, PCI `8086:51c8`
  (class 04-01, DSP enabled)
- **Codec**: Everest ES8336 on I2C2 (`8086:51ea`) at address 0x10,
  ACPI HID `ESSX8336`
- **Playback path**: PCM0P → PGA1.0 → SSP0.OUT (I2S 24/32-bit @48 kHz)
  → ES8336 → stereo speakers
- **Capture path**: DMIC0 (PDM0+PDM1, 4 channels) → EQIIR → Dmic0 (PGA)
  → PCM1C → host
- **Firmware**: SOF v2.2.6 (`sof-adl.ri`) + `sof-adl-es8336-dmic4ch-ssp0.tplg`,
  both embedded in the kext as C arrays

## What is hard-wired to this machine

The ported driver logic (ASoC / SOF / codec / IOAudio) is generic; the
machine-specific parts are currently hard-coded as follows:

| Binding | Value on this machine | Source |
| --- | --- | --- |
| PCI match IDs | `8086:51c8` etc. (Info.plist) | Info.plist |
| ES8336 I2C | I2C2 = PCI `8086:51ea`, address 0x10, HID `ESSX8336` | DSDT `\_SB.PC00.I2C2.ESSX` |
| Firmware + topology | `sof-adl.ri` v2.2.6 + `sof-adl-es8336-dmic4ch-ssp0.tplg` (embedded) | This machine's NHLT/topology choice |
| Speaker-amp GPIO | GPP_D1 (`speakers-enable`, active low); GPP_D2 is `headphone-enable` | DSDT ESSX `_CRS` GpioIo #0/#1 |
| MCLK pin | GPP_D19 (`I2S_MCLK1_OUT`, BIOS-locked, needs unlock + native func 2) | DSDT GNUM derivation |
| GPIO community base SBRG | Hand-decoded from the PNVA bitstream: `0x74932018 + 0x9c` | DSDT PNVA |
| Machine selection | `sof-essx8336` (DMI shim never matches; quirk = DMIC only) | mach_params / in-kernel DMI shim |
| Sample rate | 48 kHz only (SSP/MCLK are configured for it) | Topology + hw_params rejection |

Path toward multi-machine: enumerate all of the above at runtime from
ACPI/NHLT (GPIO mapping, SBRG, MCLK pad, codec HID/I2C address, topology
choice), and load the embedded firmware per machine.

## Layout

```
sof.kext project (this directory)
├── sof.xcodeproj               Xcode project (~200 sources, see pbxproj)
└── sof/
    ├── Info.plist              IOPCIDevice personality: matches 8086:51c8 etc.
    ├── src/
    │   ├── audio/sof_audio.cpp SOFAudioDevice/Engine: the IOAudio glue
    │   │                       (engine, timestamps, format conversion,
    │   │                       volume/mute bridge, ioreg diagnostics)
    │   ├── ioa/                IOAudioFamily source copy (instrumented)
    │   ├── port/               Linux→macOS shims: PCI/DMA, ACPI, regmap,
    │   │                       GPIO (direct pinctrl writes to GPP_D1/D2),
    │   │                       pcm/ucm stubs
    │   ├── kernel/sof_iokit.cpp The IOKit boundary: physically contiguous DMA,
    │   │                       I2C via the VoodooI2C nub (callPlatformFunction),
    │   │                       ES8336 register dumps
    │   └── fw/                 Embedded sof-adl.ri firmware + ES8336 topology
    ├── alsa/                   Linux sound/soc/sof verbatim (ipc3/pcm/topology/…)
    ├── asoc/                   Linux ASoC core verbatim (soc-core/dapm/pcm/…)
    │   └── intel/boards/sof_es8336.c   the machine driver, verbatim
    ├── codecs/                 Linux sound/soc/codecs verbatim (es8316.c is the
    │                           one actually used — ES8336 is ES8316-compatible)
    └── include/port/           Linux header shims (dmi/regmap/gpiod/…)

Repository root (../)
├── IOAUDIO_CONTRACT.md         IOAudioFamily contract study + incident history
├── IPC3_DATAFLOW_UNDERSTANDING.md  How IPC3/topology load/data path work
├── VOODOOHDA_STUDY.md          VoodooHDA reference (takeTimeStamp et al.)
├── tools/                      sof-logger (firmware log decoder) + trace scripts
├── sof-bin-2026.09.2/          SOF firmware/topology/ldc release used here
├── sof-2.15.1/, linux-v6.14/, linux-v7.3/   Linux reference trees
├── acpi/                       Disassembled ACPI of this machine (DSDT/NHLT…)
├── VoodooI2C-master/ etc.      Source of the I2C kexts ES8336 depends on
└── collect_sof_linux.sh, sof_diag.txt     Ubuntu reference-collection script
```

## Build & install

Prerequisites: Xcode (macOS 15.6 SDK), the EFI partition mounted, and
OpenCore configured with the VoodooI2C family of kexts (ES8336 I2C traffic
goes through the `VoodooI2CTransfer` callPlatformFunction; no linking and no
load-order requirement against this kext).

```sh
# Build
cd /path/to/SOF/sof
xcodebuild -configuration Release -target sof build

# Deploy into the OpenCore kexts directory (EFI volume mounted)
SRC=build/Release/sof.kext
DST=/Volumes/EFI/EFI/OC/Kexts/sof.kext
shasum -a 256 "$SRC/Contents/MacOS/sof" | cut -c1-16   # note the hash
ditto "$SRC" "$DST"                                     # rm is usually denied; ditto overwrites
shasum -a 256 "$DST/Contents/MacOS/sof" | cut -c1-16    # hashes match = deployed
```

Takes effect after a reboot. The kext matches `IOPCIDevice` for `8086:51c8`
and other ADL audio device IDs, with `IOClass=SOFAudioDevice` and bundle id
`top.resderx.kext.sof`.

## Runtime diagnostics (ioreg properties)

All state is published to the IORegistry; no kernel logs needed:

```sh
ioreg -l -w0 -p IOService -n SOFAudioEngine
```

| Property | Contents |
| --- | --- |
| `SOF-BootStep` / `SOF-Error` | boot progress stage / last error code |
| `SOF-FwState` | firmware state word |
| `SOF-Irq` | interrupt filter/thread counters |
| `SOF-Fmt` | current playback format (Hz/depth/channels) |
| `SOF-StartSteps` | engine start steps (incl. whether capture started) |
| `SOF-EngMsg` / `SOF-EngResult` | last engine command and result |
| `SOF-Pos` | 10 ms heartbeat snapshot (see below) |
| `SOF-IpcParams` | last PCM_PARAMS IPC (dir/comp_id/page-table/buf/tag/period) |
| `SOF-Bind` | FE↔BE bind snapshot (caps/widget/comp_id) |
| `SOF-Es8336` / `SOF-Es8336Regs` | codec presence / full register dump (0x00…0x45) |
| `SOF-Log`, `SOF-Log0..119` | port_log ring history (0 = newest) |
| `SOF-FwTrace0..7` | 8 hex chunks of the 64 KB firmware DMA-trace ring |

`SOF-Pos` field cheat-sheet: `out/in` = cumulative bytes, `lrate/crate` =
playback/capture DMA rate in B/s (line rate 384000 / 768000), `lpib/dpib` =
HDA stream pointers, `pp` = PPCTL, `cf..cnz%` = clip output content probe,
`icf..icnz%` = capture-ring content probe (s16 scale overall), `ich0..3` =
per-channel capture min/max/nonzero%, `pio/reg/outok/outiso…` = UserClient
IO statistics.

## Firmware log / trace decoding

- Firmware dictionary + dma-trace: `tools/sof_trace_parse.py`
  (inputs = ioreg `SOF-FwTrace*` + `sof-bin-2026.09.2/sof/sof-adl.ldc`);
  the standard decoder is `tools/logger/sof-logger`.
- The firmware here is SOF v2.2.6: after the 24-byte ldc entry header, file
  name and text advance by `align4(24+fnl+tl)` (handled in the script).
  Firmware time base = 38.4 MHz ticks.
- The dictionary contains only INFO(3)/ERR(1) entries (no TRACEV): `dai_dbg`
  logs do not exist — "didn't see a debug log" does not mean "didn't run".

## Verified issues & fixes

- **IOAudioFamily timestamp contract**: `fLastLoopTime` must be the timestamp
  of the exact wrap-around instant, and `port_asoc_pcm_position` is a
  cumulative byte counter, not the in-ring LPIB — mixing these up made every
  HAL submission fail with `IsoTooOld` and froze clipping (one of the final
  root causes of "no output").
- **convertInputSamples destination contract**: dest must be filled linearly
  from index 0, and the input ring geometry must match
  `numSampleFramesPerBuffer` — otherwise out-of-bounds kernel writes
  (the panic trilogy).
- **Capture format is S24_4LE**: PCM1C is fixed by the DAI-link fixup to
  "24 valid bits in a 32-bit container"; scaling it as S32 attenuates the
  whole capture by 48 dB. Stream declaration/conversion/`performFormatChange`
  are now unified at 24/32.
- **Multi-channel kcontrols**: `k->count` is "number of elements" (1), not the
  channel count; using it to clamp channels in `port_mixer_put_percent` zeroed
  PGA1.0's right channel and Dmic0 ch1..3 (the single-speaker +
  single-mic-channel root cause). Percentage puts now write all channels
  reported by the `info` callback.
- **DMIC unmute ramp**: advanced by the firmware `dmic_work` LL task every
  1 ms for 200 ms and completes normally; `dmic_irq_handler` only reports
  overruns and does not advance the ramp.

## Known todos / multi-machine roadmap

- [ ] **Multi-machine support (in progress)**: enumerate GPIO mapping, SBRG,
      MCLK pad, codec HID/I2C address, topology and firmware selection from
      ACPI/NHLT at runtime; remove this machine's hard-coded values
- [ ] Verify SSP BCLK=2.4 MHz (50 bits/frame) against standard 48k I2S
- [ ] Headphone jack detection (ES8336 GPIO3) and the Headphone path
- [ ] Remove the convert/clip content probes (`g_conv_live_*` / `g_clip_live_*`)
- [ ] Verify the DMIC 4-channel mapping against firmware volume/switch
