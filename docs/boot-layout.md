# Boot chain, image formats and partition roles

[中文说明](boot-layout.zh-CN.md) · [Overview](../README.md) · [Build](build.md) · [U-Boot source port](../u-boot/README.md)

This describes the integrated YLP-W00 VB (SM8850P) NixOS system as of
2026-12-25. It is an architecture and image-format reference, **not an
installation or flashing procedure**. The public repository is a source
preview. Its kernel, DTB, U-Boot ELF and minimal NixOS example are not a
complete deployable tablet image. The deployed boot integration, stage 1,
private firmware/calibration and desktop closure are not supplied here.

## Normal boot

```text
Stock boot firmware (ABL / existing EFISP; Gunyah retained)
  -> boot_a: board-specific ARMd + U-Boot development loader
     (Android boot image v4 carrier; execution in the ARM64 EL1 guest)
  -> recovery_a: raw ext4 boot volume, read by U-Boot's own UFS driver
     /Image                 ARM64 Linux kernel
     /board.dtb             matching Linux board description
     /initramfs.cpio.gz     matching external early userspace
     /cmdline               matching Linux boot parameters
  -> Linux: uses its own UFS driver; early userspace runs from RAM
  -> userdata: ext4 root volume, YLP-ROOTFS
     switch_root to the prepared NixOS system generation -> systemd / desktop
```

The deployed development loader (DEV19) was verified with an ext4 boot volume
and a persistent NixOS root. Routine kernel updates replace that boot volume
without replacing the loader or reinstalling the root filesystem. The
U-Boot control DT describes resources for the loader; the Linux board DTB
and runtime firmware memory information are composed for the kernel.
They are not interchangeable. U-Boot reads and hands off; it is not a
second running Linux, and the chain does not use kexec or GRUB.

The [public U-Boot port](../u-boot/README.md) establishes source replay,
linking and host-side read behavior. It is not the deployed DEV19 package
and **the public U-Boot ELF has not been boot-tested on a tablet**.

## The five target partitions

These are existing named GPT partitions, not a new partition table.
Capacities below are from the verified YLP-W00 VB layout; confirm the
actual physical device and capacity rather than assuming a fixed Linux
block device number, GUID or userdata size.

| GPT partition | Format / capacity | Role and current boundary |
| --- | --- | --- |
| `boot_a` | Android boot image v4 carrier, 96 MiB partition | Current fixed ARMd + U-Boot development loader. It reads Linux boot files from `recovery_a`. Not the everyday Linux kernel image, an ext4 filesystem or an ESP. |
| `recovery_a` | Raw ext4 filesystem image, 64 MiB partition, 4 KiB blocks, no journal in the verified boot volume | Current main Linux boot volume. Four files at the filesystem root, matched to the intended NixOS generation. It replaces the stock recovery content in the integrated system; it is not an Android recovery ramdisk or an Android boot image. |
| `userdata` | Single raw ext4 filesystem, label `YLP-ROOTFS`; capacity depends on storage SKU | Current persistent NixOS root, Nix store, system profiles, home and user data. The stock Android data format is different; conversion removes the old contents. No nested GPT or ESP. |
| `boot_b` | Android boot image v4 carrier, 96 MiB partition | Intended separate RAM-resident Linux rescue with its own built-in initramfs. A B1 rescue runtime reached RAM and NCM SSH in historical integrated testing; actual source slot provenance and complete storage maintenance/recovery coverage were not established in that test. Not part of routine kernel updates. Do not assume a fresh device already has B1 or automatic fallback. |
| `recovery_b` | 64 MiB existing partition; planned raw ext4 boot volume | Reserved for a previous known-good kernel/DTB/initramfs/cmdline set. Dual recovery-volume selection in U-Boot is a future feature, not an established deployment or automatic A/B fallback. Ordinary daily updates do not write it. Its current contents must be identified on the actual device; a stock recovery partition is an Android v4 container, not this planned ext4 volume. |

The firmware's Android A/B slot selection and a future U-Boot menu choosing
between two recovery volumes are different mechanisms. Do not conflate
selecting firmware slot B with selecting a second Linux kernel.
Keep ABL, EFISP, Gunyah, the GPT and all other partitions intact.
Back up essential data and keep a verified, device-specific recovery route
before any installation. This repository does not provide a bootloader
unlock, partition migration, verification-policy modification or flasher.

## Which build output is which?

| File or build output | Meaning | Where it belongs in the integrated layout |
| --- | --- | --- |
| Public U-Boot `u-boot` ELF | Linkable AArch64 loader executable, not a partition image | Input to a separate board-specific loader packaging/integration workflow, not directly `boot_a`. |
| Integrated loader `boot.img` | Android v4 carrier with ARMd and the matching loader | `boot_a` only in the validated pairing; not distributed. |
| Kernel `arch/arm64/boot/Image` | Raw ARM64 Linux kernel binary | `/Image` inside `recovery_a`, not a standalone Android boot or recovery image. |
| Linux board DTB | Compiled effective board topology for that kernel/configuration | `/board.dtb` inside the boot volume; not the U-Boot control DTB. The public base DTB is not the integrated daily DTB. |
| `initramfs.cpio.gz` | Compressed CPIO with PID 1, required drivers, firmware and early root handoff | `/initramfs.cpio.gz` inside the boot volume; this separate file is not a filesystem image. |
| `cmdline` | Text parameters and the selection of the matching NixOS generation | `/cmdline` inside the same volume. Device-specific values are not generic defaults. |
| `recovery_a.ext4` | Entire raw, no-nested-partition ext4 boot volume | The verified integrated format of `recovery_a`; private deployment artifact. |
| NixOS `rootfs.ext4` | Persistent root filesystem, including the intended system closure | `userdata`; the public [minimal stage 2 example](build.md#4-evaluate-the-nixos-example) is an input/reference, not a standalone bootable desktop image. |

A measured integrated daily boot volume on 2026-12-24 was 64 MiB
(67,108,864 bytes). The files inside it were: Image 24.78 MiB,
initramfs.cpio.gz 31.54 MiB, board.dtb 0.13 MiB and a 312-byte command line.
The DEV19 development loader's documented per-file limits are
32 MiB each for Image and initramfs, 256 KiB for the DTB, and 1–1535 bytes
for the single-line command line. All files must also fit together with
the ext4 metadata. These are limits of that integrated loader version,
not universal Linux limits or a guarantee that any conforming image boots.
Keep the full Image/configuration/DTB/initramfs/module and system-generation
pairing; the same kernel release string alone is not enough.

## What the source-only build does and does not reproduce

- [Kernel build](build.md) reproduces the preview Image, selected modules
  and DTBs; it omits the complete installed stage 1 and private inputs.
- [U-Boot build](../u-boot/README.md) produces the independent source-port
  ELF, not an installable ARMd/carrier bundle.
- [NixOS example](../nixos/) produces an ARM64 minimal stage 2 closure and
  ext4 root image when an appropriate builder is available. It does not
  produce the integrated desktop, credentials or installation workflow.
- The integrated recovery and persistent root require compatible local
  firmware, board inputs, provisioning and recovery arrangements not
  distributed here. Required proprietary material must be lawfully
  supplied by each device owner. See [licensing](../LICENSE.md).

Do not flash any public build output as a replacement partition merely
because its filename looks like an image. Inspect locally generated files
offline (for example, `file`, `e2fsck -fn` and read-only `debugfs` on
the ext4 image, and SHA-256 for the matched build artifacts), not on a
mounted live filesystem. The current source preview is a reproducible
development reference, not a one-click first installation.
