# Mainline Linux on HONOR MagicPad 3 Pro

**YLP-W00 VB · SM8850P · Linux v7.4 · ARM64 · source preview**

[中文导览](docs/zh-CN.md) · [Build](docs/build.md) · [Boot and partitions](docs/boot-layout.md) · [U-Boot](u-boot/README.md) · [Hardware results](docs/hardware.md) · [Integration](docs/integration.md) · [Patch guide](docs/sources.md)

This independent port contains Linux patches, device trees, a U-Boot port,
Pogo keyboard and touchpad support, and a minimal NixOS stage 2 example.
HONOR does not maintain it. Some changes are board-specific and remain outside
upstream Linux.

**Start with an offline build.** The public target uses an inherited display
framebuffer and omits the tablet's boot integration, firmware, calibration
and personal desktop. There is no flashable image. Keep the base DTB off
a working tablet. See [boot and partition formats](docs/boot-layout.md)
for the integrated system and how the artifacts relate to one another.

## Current hardware status (2026-12-24)

These results are from the integrated NixOS system on one YLP-W00 VB,
not from flashing the public base device tree. The port now supports
daily desktop use, while several features still need further work.

| Area | Integrated tablet status |
| --- | --- |
| Boot and storage | NixOS boots from UFS; MCQ, root filesystem access and wake recovery have been tested. |
| Display and GPU | Native dual-DSI 3200 × 2136 display at 120/165 Hz and hardware-accelerated Wayland desktop. The [165 Hz peak-bandwidth fix](docs/hardware.md#165-hz-peak-bandwidth) passed short testing; the owner has since reported no further corrupt frames in normal use. Long-term reliability remains under observation. |
| Touch and Pogo | Touchscreen, keyboard and touchpad work. Escape on the Pogo keyboard remains a known issue. |
| Wi-Fi, Bluetooth and sensors | Wireless traffic, Bluetooth and motion/light sensors have been demonstrated; wake and reconnection remain subject to ongoing testing. |
| Audio and media | Speaker playback, stereo microphone capture and hardware video decoding work. Capture level, the third microphone and noise reduction remain to be addressed. |
| USB-C | Native dual-role USB, 480 Mbps peripheral NCM and **5 Gbps USB Host storage** have been demonstrated. 10 Gbps, USB 2-only Host compatibility and all role/orientation transitions are not fully validated. DP Alt Mode is not enabled. |
| Suspend | Battery-only s2idle resume and [overnight standby](docs/hardware.md#battery-only-resume) passed on the integrated system. One 7 h 15 min run lost 2 percentage points of battery charge (about 135 mW estimated average). |
| Android apps | The owner confirmed a Droidloom test passed on the updated integrated kernel. This repository contains kernel configuration support, not the Android userspace or a Droidloom NixOS package. |
| Remaining feature work | Camera, third-microphone routing and spatial noise reduction, DisplayPort output, and peripheral/desktop refinements. See [hardware results and limits](docs/hardware.md). |

### Battery-only suspend on Linux 7.4

The short unplugged test recorded CPU5 returning from SS3, CPU0 returning
first, and 64.60 s of APSS residency. An RTC alarm and a PCIe wake event
were recorded. The [sleep policy patch](kernel/0072-ylp-s2idle-shared-memory.patch)
keeps minimum AP sleep bandwidth requests on SN0, SH0 and MC0. A preceding
build stayed dark with USB unplugged. The subsequent overnight wake is
encouraging, but the exact failure mechanism, CX/DDR residency and
long-term repeatability are not established.

## What the source includes

| Area | Status |
| --- | --- |
| Kernel and board | [78 patches](kernel/series) and [21 board files](board/). A clean replay matched [471 source digests](kernel/files.sha256). |
| USB and storage | [Optional device trees](docs/integration.md#native-usb-rtc-and-ufs) for PMIC RTC, UCSI, dual-PHY OTG and UFS MCQ. Use the corresponding kernel and tree together. |
| Desktop power management | [Optional NixOS sources](nixos/desktop/) use standard systemd suspend with a single `freeze` target. The separate [PCM40 sleep client](kernel/pcm40/) requires the integrated sound card driver. The minimal example leaves both disabled. |
| Android container prerequisites | The [optional ARM64 profile](docs/build.md#droidloom-on-arm64) includes Binder, PSI, DMA-BUF heaps, filesystem and network prerequisites. |
| U-Boot | [Five patches](u-boot/README.md) reproduce 68 port files. The board ELF links and the in-memory read test passes. The tablet uses a separate integration. |

## Try the source

From this checkout on x86-64 Linux, use Nix and a Linux Git repository
containing [the pinned commit](kernel/upstream). Create the workspace
outside any Git checkout.

```sh
nix-shell --pure
work=$(mktemp -d)
tools/prepare.sh /path/to/linux-git "$work/linux"
tools/test.sh
tools/build.sh "$work/linux" "$work/obj" check
tools/build.sh "$work/linux" "$work/obj" full
```

The [build guide](docs/build.md) includes a fresh clone, expected outputs,
the optional tracing build and NixOS evaluation.

For the independent U-Boot build, use its [own shell and instructions](u-boot/README.md#reproduce-the-build).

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
