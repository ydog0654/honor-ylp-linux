# BM01 local build and independent RAM diagnostics / BM01 本地构建

[中文](README.zh-CN.md) · [Public U-Boot build](../../u-boot/README.md) ·
[First-install guide](../../docs/reproduce-from-zero.md) · [Layout](../../docs/boot-layout.md)

These entry points run on a host and read/write **ordinary files only**. They
produce a matching control DTB, private pairing records, a BM01 pre-signing
payload, and an optional experimental RAM diagnostic archive. No physical
partition access, signing keys, firmware state changes, or flash commands.
The payload is **not a verified/deployable boot image**. A verified, authorized
platform signing/packaging and recovery route remains a separate prerequisite.

## 1. Rebuild the exact BM01 control DTB

The control tree is distinct from the Linux daily DTB. The four historical
board sources in [control/](control/) come from the original board Linux
tree used for B1/B2 and the tested BM01 carrier (historical source revision
`3f9b0cb4357a2de048630d1371eed340b7f44378`). Their 30 dependency files
are byte-identical to the pinned public Linux v7.4 revision; they are fetched
from that revision, not copied from device dumps. The three board sources with
SPDX tags retain BSD-3-Clause. The reserved-memory board source is included
under the kernel default GPL-2.0-only terms; no separate BSD grant is claimed.
No device identity or stock firmware bytes are embedded.

From the repository root, in its pinned `nix-shell --pure shell.nix`:

```sh
# LINUX_GIT contains the public pinned commit in kernel/upstream.
# CONTROL_WORK is a new ordinary directory, not a device.
bash reproduce/loader/build-control.sh "$LINUX_GIT" "$CONTROL_WORK"
```

Result: `$CONTROL_WORK/control.dtb`, **115784 bytes**, SHA-256
`73e334e1a4bac68b90044e064a41f1900158e8fd971e88eb90d7fa21c64c3ff8`.
The script rejects any different digest. This has been independently
compiled from scratch in the public Nix shell and matched the integrated
BM01 and B2 control tree byte for byte. Do not substitute another DTS/DTB,
even the current Linux board tree, for it.

## 2. Collect the target's own partition pairing records and build the payload

Obtain the six primary UFS GPT backups from the owner's own authorized
device backup and save private ordinary files, named
`lun0-primary.bin` through `lun5-primary.bin`. See the complete
[device information and backup guide](../../docs/reproduce-from-zero.md#1-establish-the-target-and-owner-choices)
and [stage 1 input description](../../stage1/README.md). Each file is
the first logical block (LBA 0), header (LBA 1) and complete primary GPT
entry array for its physical LU, in 4096-byte logical blocks.
File sizes and expected array pages for this supported 512 GB board
layout are:

| Physical LU | entry-array pages | primary record bytes |
| --- | ---: | ---: |
| 0 | 3 | 20480 |
| 1 | 1 | 12288 |
| 2 | 1 | 12288 |
| 3 | 1 | 12288 |
| 4 | 4 | 24576 |
| 5 | 1 | 12288 |

Some firmware versions or storage capacities may differ. Validate both
primary and backup records, observed LUN identities, actual geometry and
boot prerequisites independently. The helper below accepts only this
specific primary layout and checks GPT CRCs, GUID uniqueness, partition
ranges, positions and overlap. It does not establish current successful
slot state or backup GPT agreement. Unknown layouts are blockers; do not
change the partition table to satisfy this check. Never use records from
a different tablet.

```sh
# Run in pinned shell. All paths are absolute. Both output dirs must be new,
# with an existing parent outside Git, in the owner's private workspace.
python3 -B reproduce/loader/bm01.py layout "$RECORDS" "$PAIR"
```

The pairing directory includes `layout.sha256`, `etc/userdata.sha256`,
`etc/userdata.range` (512-byte sectors), the owner-local
`userdata.partuuid`, `bm01.sha256`, and `selection.bin`. These are
not public files. Supply the same `layout.sha256`, userdata digest/range
to the stage-1 build together with the **new** root filesystem's own
identity, actual NixOS closure and matching modules. The selection defaults
to Linux A and does not modify firmware state.

Build U-Boot by the existing [public instructions](../../u-boot/README.md)
first. The normalized ELF must match that page's pinned v0.1.2 digest.
Using the same pairing inputs and rebuilt control tree:

```sh
python3 -B reproduce/loader/bm01.py payload \
  "$RECORDS" "$PAIR" "$UBOOT_OBJ/u-boot" "$CONTROL_WORK/control.dtb" "$OUT"
```

This verifies the six immutable layout bindings and target-specific BM01
selection again, normalizes the ELF and checks its pinned digest and
relocated runtime copy, then produces a 2 MiB `ARMd`, a standard Android v4
pre-signing `android-v4.payload`, and `SHA256SUMS`. It writes new
ordinary files only and checks their readback. It never emits a final
`boot_a.img`. Obtaining a final verified carrier requires a valid
platform-authorized packaging/signing path; this guide does not provide
one, and does not alter or remove boot verification. If authorization or
the working recovery route is unavailable, stop at the intermediate files.
A checksum only establishes file identity, not authorization to boot.
Do not distribute another unit's locally generated payload.

Tests: synthetic GPT positive case, seven negative cases
(bad CRCs, geometry/size, missing/overlapping or wrong-length targets),
existing-output and independent stage-1 mismatch rejection; actual
pinned U-Boot ELF plus regenerated control DTB used for the full
pre-signing payload/readback check. To reproduce:

```sh
python3 -B reproduce/loader/test-bm01.py
python3 -B reproduce/loader/test-bm01.py "$UBOOT_OBJ/u-boot" "$CONTROL_WORK/control.dtb"
```

## 3. Independent rescue: what is available and what remains blocked

The existing BM01 Rescue menu expects a separate Android v4 carrier for
`boot_b` (96 MiB partition). The rescue code in
[patch 0006](../../u-boot/patches/0006-ylp-boot-manager.patch) checks
the header, raw ARM64 Image and embedded RAM-rescue marker; it passes
the original HLOS FDT. Unlike normal Linux A/B, the independent rescue
kernel must itself have a compatible board-DT handoff, forced command line,
and built-in initramfs. A normal current daily Image expecting BM01's
composed Linux board DT and external initramfs is not a substitute.

The historical B2 candidate remains independently unaccepted on device.
Its archived implementation provenance is:

| Component | Provenance and boundary |
| --- | --- |
| Historical rescue Linux | `3f9b0cb4357a2de048630d1371eed340b7f44378` atop `292ac9b693fa0ccb541abb54c60a8507507ce364`, 7.4-rc6, **not** the current public v7.4. The 43 historical changed files and the B1/B2-specific HLOS handoff/config require a separate licensed, reviewed source export. |
| Historical control DTB | Exact public build above; this input is now reproducible. |
| Historical B1/B2 RAM userspace | B1 project revision `99b85ced14f510931d4b197194e0c98e2f2e61fd`, formerly in `nixos/rootfs/rescue`; B2 extends that archive with e2fsprogs 1.47.4, read-only volume inspector, independent diagnostic report. Original archive included owner's own pairing and public key. Not a redistributable exact archive; still needs a reviewed rebuild recipe from public dependencies plus each owner's own private records. |
| Existing verification | The B2 offline checks verified embedded control DT, built-in initramfs and same-kernel PHY module. Generic diskless virtual testing is not a B2 target-device boot. Final authorized carrier packaging remains a separate prerequisite. |

For continued development without relying on another user's old rescue
archive, the repository now includes a deliberately minimal **RAM
diagnostic archive candidate**. It logs RAM-root/kernel and partition
enumeration, starts no server or shell, and makes no storage mount/replay
or repair. This is a useful input for developing a fresh rescue kernel,
not historical B2 and not a flashable artifact.

```sh
# Pinned aarch64 builder or appropriately configured host:
busybox=$(nix-build stage1/runtime.nix --no-out-link -A busybox)
# In pinned shell:
python3 -B reproduce/loader/ram-diagnostic.py "$busybox/bin/busybox" "$RESCUE_WORK"
```

The archive uses the public stage1 deterministic newc encoder, validates
a static AArch64 BusyBox executable, verifies init syntax and ordinary-file
readback. Two independent builds with the pinned BusyBox succeeded and
matched. The new kernel still needs a source-reviewed replacement for the
historical trusted HLOS-to-control-DT handoff; the isolated archive must
be embedded in that exact kernel with a paired configuration and checked
as a separate RAM system. Its device boot, NCM/SSH, storage readiness and
recovery have **not** been established. Do not send or flash this archive.

The full board B2 build and the final verified carrier therefore remain
explicit blockers in a clean public reproduction. No security-check
workarounds, private credentials, stock binaries or device-specific
identity records are included in this addition.
