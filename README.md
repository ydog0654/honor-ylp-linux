# Mainline Linux on HONOR MagicPad 3 Pro

**YLP-W00 VB · SM8850P · Linux v7.4-rc6 · ARM64 · source preview**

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
| Public source | A clean replay of 28 patches and the board files matched 445 source digests. The ARM64 kernel, base DTB, 34 in-tree modules and two external relay modules built. The NixOS root filesystem derivation evaluated. |
| [U-Boot source](u-boot/README.md) | Five patches against the pinned upstream commit reproduce 68 port files. The board ELF links and the in-memory read test passes. The deployed loader uses a separate integration. |
| Integrated tablet | The fifth integration run on one VB tablet covered NixOS boot, root filesystem reads, Wi-Fi traffic, Bluetooth, video, audio, touch, the keyboard and one USB-connected suspend and wake. [Read the measurements and limits](docs/hardware.md). |
| Still open | Unplugged wake remains unresolved. The owner accepted this batch with two follow-ups, occasional single-frame corruption and quiet microphone capture. The public build has no on-device result. |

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
