# Mainline Linux on HONOR MagicPad 3 Pro

**YLP-W00 VB · SM8850P · Linux v7.4 · ARM64 · source preview**

[中文导览](docs/zh-CN.md) · [Build](docs/build.md) · [U-Boot](u-boot/README.md) · [Hardware results](docs/hardware.md) · [Integration](docs/integration.md) · [Patch guide](docs/sources.md)

This independent port contains Linux patches, device trees, a U-Boot port,
Pogo keyboard and touchpad support, and a minimal NixOS stage 2 example.
HONOR does not maintain it. Some changes are board-specific and remain outside
upstream Linux.

**Start with an offline build.** The public target uses an inherited display
framebuffer and omits the tablet's boot integration, firmware, calibration
and personal desktop. There is no flashable image. Keep the base DTB off
a working tablet.

## Battery-only suspend on Linux 7.4

One integrated YLP-W00 VB **resumed automatically with USB unplugged**.
Once the USB controller was runtime suspended, the owner selected Suspend
in GNOME. The screen came back on before the cable was reconnected.
CPU0 was the first core to return. CPU5 completed the SS3 request, and
the application subsystem recorded **64.60 seconds** of residency. The RTC alarm interrupt advanced once. The PCIe root port
also registered a wake event.

The [sleep policy patch](kernel/0072-ylp-s2idle-shared-memory.patch) keeps a
minimum application processor bandwidth request on three shared paths during s2idle. The
previous build stayed dark in the same test. One successful cycle leaves
the exact cause, repeatability, CX and DDR residency and overnight drain
open. [Measurements and limits](docs/hardware.md#battery-only-resume).

## What the source includes

| Area | Status |
| --- | --- |
| Kernel and board | [78 patches](kernel/series) and [21 board files](board/). A clean replay matched [471 source digests](kernel/files.sha256). The [dual-PHY OTG option](docs/integration.md#native-usb-rtc-and-ufs) passed offline checks. Tablet validation remains open. |
| USB and storage | [Optional device trees](docs/integration.md#native-usb-rtc-and-ufs) for PMIC RTC, UCSI data roles, dual-PHY USB and UFS multi-circular queues. The integrated peripheral enumerated at 480 Mbps in both orientations. SuperSpeed throughput and USB host operation await hardware tests. |
| Desktop power management | [Optional NixOS sources](nixos/desktop/) use the standard systemd suspend service with a single `freeze` target. The separate [PCM40 sleep client](kernel/pcm40/) requires the integrated sound card driver. The minimal example leaves both disabled. |
| Display and media | The integrated desktop passed a [short dual-rate test with the 165 Hz peak floor](docs/hardware.md#165-hz-peak-bandwidth), recorded and played audio and decoded video. [Display underruns, a playback stall and quiet capture](docs/hardware.md) remain under investigation. |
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
