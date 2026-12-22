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

## What works today

| Scope | Evidence |
| --- | --- |
| Public source | A clean replay of 48 patches and the board files matched 448 source digests. Both ARM64 configurations passed the build checks and compiled the MSM DRM directory. [Verification scope](docs/sources.md#public-verification). |
| [U-Boot source](u-boot/README.md) | Five patches against the pinned upstream commit reproduce 68 port files. The board ELF links and the in-memory read test passes. The deployed loader uses a separate integration. |
| Integrated tablet | On one VB tablet, Linux 7.4 booted NixOS, reconnected the sensor service, recorded and played audio, decoded video and returned from one USB-connected suspend. An earlier display build completed 120 → 165 → 120 Hz. Both interfaces later reported underruns at 165 Hz. The latest twelve display patches have offline coverage only. [Read the measurements and limits](docs/hardware.md). |
| Still open | Unplugged wake remains unresolved. Firefox video stalled once while audio continued, then recovered. Long-term display stability and quiet microphone capture remain under observation. The public build has no on-device result. |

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
| [nixos](nixos/) | Minimal stage 2, independent readiness helpers and offline tests |
| [tools](tools/) | Source preparation, builds, DT wiring checks, mock tests and optional diagnostics |

For attribution, redistribution and the firmware boundary, see
[licensing by directory](LICENSE.md).
