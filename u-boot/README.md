# U-Boot for YLP-W00 VB

[Linux and NixOS overview](../README.md) · [中文导览](../docs/zh-CN.md) · [Boot and partition formats](../docs/boot-layout.md) · [Licensing](../LICENSE.md)

This directory contains the **source port** for the HONOR MagicPad 3 Pro
(SM8850P). It builds an AArch64 U-Boot ELF for the tablet's EL1 handoff.
The board code handles clocks, regulators, interconnects, UFS reads,
interrupts, DMA shutdown and the device tree passed to Linux.

**Build and inspect offline.** The ELF alone cannot boot a tablet. The
device-specific control tree, selection data, firmware, packaging and
installation tools are outside this export. The public Linux base DTB
does not provide the U-Boot control tree.

## Reproduce the build

Start in the repository root on x86-64 Linux with Git and Nix. Use the
[U-Boot shell](shell.nix) for its AArch64 cross compiler. It shares the
project's Nixpkgs pin with the Linux build.

```sh
nix-shell --pure u-boot/shell.nix
work=$(mktemp -d)
git init -q "$work/upstream"
git -C "$work/upstream" fetch --depth=1 https://github.com/u-boot/u-boot.git \
  "$(cat u-boot/upstream)"
u-boot/prepare.sh "$work/upstream" "$work/src"
u-boot/test.sh "$work/src"
u-boot/build.sh "$work/src" "$work/obj"
```

An existing Git repository containing [the pinned commit](upstream) also
works. Give [prepare.sh](prepare.sh) a fresh destination outside any
checkout. It archives the commit without changing the input checkout,
applies the [five patches](series), adds the [board defconfig](configs/ylp_w00_defconfig)
and verifies [69 file digests](files.sha256).

[build.sh](build.sh) configures a dedicated output directory, checks the
board options, links `"$work/obj/u-boot"` and checks the architecture,
required functions and unresolved symbols. A successful run prints
`Verified YLP-W00 AArch64 ELF`. Debug information can include local build
paths, so compare the source manifest and resolved configuration first.

## Source map

| Patch | Purpose |
| --- | --- |
| [0001](patches/0001-ylp-volume-and-ufs.patch) | Read the selected volume through the block, SCSI and ext4 layers. Keep the virtual PCI UFS test command separate from the board configuration. |
| [0002](patches/0002-ylp-power-and-clock-providers.patch) | Supply RPMh votes, clocks, regulators, power domains, reset and interconnects. |
| [0003](patches/0003-ylp-sm8850-ufs-host.patch) | Bring up the SM8850 UFS controller and PHY, handle completion and read the boot files. |
| [0004](patches/0004-ylp-dma-and-irq-lifecycle.patch) | Manage translated DMA, interrupt state, quiescence and cleanup. |
| [0005](patches/0005-ylp-arm64-entry-and-fdt.patch) | Preserve the incoming ARM64 context, check the memory layout, compose the FDT and hand off to Linux. |

Apply the whole series in order. The native profile checks the selected
volume and expected file digests. It excludes the QEMU command, the
interactive shell and ext4 writes. The private development loader used
in the later integrated Linux tests has a different volume contract.
This source release keeps the original validation path.

## Revisions and verification

| Item | Value |
| --- | --- |
| [Upstream U-Boot](https://github.com/u-boot/u-boot/tree/e82ab63cb18f9abefde245ac9757e112749dcabf) | `e82ab63cb18f9abefde245ac9757e112749dcabf`, version string `2027.01-rc3` |
| Port source before deployment changes | `a9902cf8f9b46121493b4074adbbad322e64377a` |
| Resolved `.config` SHA-256 | `9a21a133a5968748c6df8a3beae0f7cc163d872d5d37e2054ef3fcbd235e72e7` |

The upstream Git tree was checked against the original base. All 68
changed code files matched the port after replay. The original planning
note was left out. The added defconfig reproduced the archived build
configuration. The ELF built from the patches and the ELF rebuilt from
the port matched byte for byte after removing debug information.

[The read test](read-test.c) compiles `fs_devread()` from the prepared
sources against an in-memory block device. It checks data on aligned,
partial and cross-block reads. The original base reported success after
a failed 128-byte request. The port reports the error, stops at each
failed transfer of a split read and accepts a subsequent retry. No
physical device or disk image is used.

The checks establish source replay, linking and host-side read behavior.
The [integrated tablet results](../docs/hardware.md) apply to the separate
deployed system. This public ELF has no on-device or QEMU boot result.
