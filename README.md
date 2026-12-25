# Mainline Linux on HONOR MagicPad 3 Pro

**YLP-W00 VB · SM8850P · Linux v7.4 · ARM64 · source preview**

[中文导览](docs/zh-CN.md) · [Getting started](docs/getting-started.md) · [Hardware status](docs/hardware.md) · [Build](docs/build.md) · [Boot layout](docs/boot-layout.md) · [Contributing](CONTRIBUTING.md) · [Changelog](CHANGELOG.md)

This independent port contains Linux patches, device trees, a U-Boot port,
Pogo keyboard and touchpad support, and a minimal NixOS stage 2 example.
HONOR does not maintain it. Some changes are board-specific and remain outside
upstream Linux.

**Start with an offline build.** The public target uses an inherited display
framebuffer and omits the tablet's boot integration, firmware, calibration
and personal desktop. There is no flashable image. Keep the base DTB off
a working tablet. See [boot and partition formats](docs/boot-layout.md)
for the integrated system and how the artifacts relate to one another.

## Current hardware status (2026-12-25)

The integrated NixOS system on one YLP-W00 VB supports daily desktop use.
Highlights include:

- Native UFS boot, MCQ and hardware-accelerated Wayland at 3200 × 2136,
  120/165 Hz.
- Touch, Pogo keyboard and touchpad, wireless, speaker playback,
  stereo recording and hardware video decoding.
- [Earlier touchscreen startup and adaptive backlight](docs/hardware.md#desktop-startup).
  On the latest measured boot, touch input was ready before the login shell.
- USB-C dual role, including 480 Mbps NCM peripheral and 5 Gbps Host
  mass storage (negotiated USB link rate, not disk throughput).
- Battery-only s2idle wake, including an overnight 7 h 15 min run with
  83% → 81% indicated charge (about **135 mW** estimated average).
- An owner-reported successful Droidloom test on the integrated system.

These are integrated-device results, not tests of the public base DTB.
The [current hardware status and evidence](docs/hardware.md) are the
authoritative reference for working, partially validated and remaining
features. Camera, three-microphone processing and external DisplayPort
are not complete. Sleep reliability and display artifacts remain under
observation.

## What the source includes

| Area | Status |
| --- | --- |
| Kernel and board | [82 patches](kernel/series) and [21 board files](board/). A clean replay matched [477 source digests](kernel/files.sha256). [Sleep diagnostics](docs/build.md#sleep-diagnostics) are optional. |
| USB and storage | [Optional device trees](docs/integration.md#native-usb-rtc-and-ufs) for PMIC RTC, UCSI, dual-PHY OTG and UFS MCQ. Use the corresponding kernel and tree together. |
| Desktop power management | [Optional NixOS sources](nixos/desktop/) use standard systemd suspend with a single `freeze` target. The separate [PCM40 sleep client](kernel/pcm40/) requires the integrated sound card driver. The minimal example leaves both disabled. |
| Android container prerequisites | The [optional ARM64 profile](docs/build.md#droidloom-on-arm64) includes Binder, PSI, DMA-BUF heaps, filesystem and network prerequisites. |
| U-Boot | [Five patches](u-boot/README.md) reproduce 68 port files. The board ELF links and the in-memory read test passes. The tablet uses a separate integration. |

## Start here

| Goal | Read next |
| --- | --- |
| Understand the project and reproduce the public source | [Getting started](docs/getting-started.md) |
| Build the kernel, DTBs and optional profiles | [Build guide](docs/build.md) |
| Understand which image belongs to which layer | [Boot chain and partition formats](docs/boot-layout.md) |
| Build the independent U-Boot source port | [U-Boot guide](u-boot/README.md) |
| Integrate board services or review Linux patches | [Integration](docs/integration.md) · [Patch guide](docs/sources.md) |
| Report a problem or submit a patch | [Contributing](CONTRIBUTING.md) |
| See what changed | [Changelog](CHANGELOG.md) |

## Find the code

| Directory | Contents |
| --- | --- |
| [board](board/) | Base DTS, PMIC and PHY wiring, optional radio and audio fragments |
| [kernel](kernel/) | [Ordered patches](kernel/series), preview configuration, [source checksums](kernel/files.sha256) and [credits](kernel/CREDITS) |
| [u-boot](u-boot/) | Board patches, defconfig, AArch64 ELF build and mock read test |
| [pogo](pogo/) | UART relay client, UHID keyboard and touchpad, cover and display handling |
| [nixos](nixos/) | Minimal stage 2, optional desktop modules, USB handoff and offline tests |
| [tools](tools/) | Source preparation, builds, DT wiring checks, mock tests and optional diagnostics |

For attribution, redistribution and the firmware boundary, see
[licensing by directory](LICENSE.md).
