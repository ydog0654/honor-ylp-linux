# Agent guide: source build and integration

[中文](agent-guide.zh-CN.md) · [Overview](../README.md) · [Full-system inputs](full-build.md) · [Hardware evidence](hardware.md) · [Reproduction from zero](reproduce-from-zero.md)

This is the handoff guide for coding agents and developers reproducing the
HONOR MagicPad 3 Pro **YLP-W00 VB / SM8850P / ARM64** port. The current public
source release is v0.1.3, based on Linux v7.4. The objective is to reproduce
the available components, identify missing local inputs, and deliver a
matched build, not to guess an installation method.

> For already-unlocked devices prepared for authorized custom-system boot. **Use at your own risk.** This repository does not distribute an installer or flashable images.
> First installation replaces the original userdata contents and can leave
> the tablet unable to boot. The owner must independently back up data,
> prepare recovery and accept the risk. Do not operate physical partitions
> without explicit owner authorization. An offline build, a generic virtual
> machine boot or earlier hardware evidence is not acceptance of a new device.

For a new unit, read the [workflow index (Windows/macOS included)](../reproduce/README.md) and the [reproduction manual](reproduce-from-zero.md) first. It covers stock partition/file sources, the owner’s account/desktop/software choices, NixOS building, device-specific root pairing and staged diagnosis.

## 1. Establish the goal and revision

- **Research or reproduce:** begin with the public preview. It needs no
  physical tablet or proprietary firmware.
- **Build the integrated daily system:** inventory the matching board inputs
  and check which packaging stages remain unavailable.
- **Maintain an existing NixOS installation:** build ordinary files first;
  retain the running kernel, referenced system generations and known-good
  rollback artifacts.
- **First installation:** the owner must perform this separately, with all
  required inputs, device checks and a recovery route available. If a
  required input or loader packaging step is missing, report the blocker.
  Never substitute preview outputs for integrated deployment artifacts.

For first installation use the v0.1.3 source release shown below; the historical v0.1.2 tag does not include the new reproduction entry points. Choose another matching snapshot only when explicitly requested.  Record the
full commit ID and use the tools, configuration and matching sources at that
revision. Do not mix outputs from unrelated builds.

## 2. Boot architecture and partition map

The device runs an ARM64 EL1 guest with the original ABL, EFISP, Gunyah and
GPT retained. BM01 in boot_a selects and reads a complete Linux boot volume;
Linux takes over UFS, runs its external initramfs, and switches to the
chosen NixOS generation on userdata.

| Partition | Integrated format | Purpose |
| --- | --- | --- |
| boot_a | Android boot image v4, 96 MiB | ARMd + U-Boot BM01; a standalone ELF is not this image |
| boot_b | Android boot image v4, 96 MiB | Independent RAM rescue system, not distributed |
| recovery_a | Raw ext4, 64 MiB, 4 KiB blocks, no journal | Primary Linux volume |
| recovery_b | Optional matching 64 MiB ext4 volume | Spare kernel; manual B selection and return to A tested on the development device |
| userdata | Raw ext4, label YLP-ROOTFS | Shared persistent root, Nix store, generations and personal data |

Linux A/B select **kernel volumes**, not the Android firmware active slot.
Each selected volume contains Image, board.dtb, initramfs.cpio.gz and cmdline.
Linux uses direct handoff, not kexec. Preserve partition boundaries and all
other firmware partitions. See [boot layout](boot-layout.md) for file formats,
size limits and optional version metadata.

Before installation, the owner must verify the exact board revision,
partition identities and capacities, unlock and custom-system boot readiness,
the existing successful firmware A slot and an available recovery route.
Any necessary vbmeta configuration is the owner's independent prerequisite;
this port does not provide an unlocking or verification-modification tool.
An already prepared device does not require repeating that preparation.
Never forge a success mark or change verification to satisfy a check.

## 3. Prepare the sources

Use an ordinary Linux user account, Git, Nix, suitable architecture builders,
and sufficient disk space. Keep build workspaces outside Git checkouts in
ASCII-only paths. Serialize heavy builds and VMs when memory is constrained.

```sh
git clone https://github.com/ydog0654/honor-ylp-linux.git
cd honor-ylp-linux
git switch --detach v0.1.3
git rev-parse HEAD
```

Record the exact commit behind v0.1.3. Do not switch back to the historical tag and expect the new reproduction files to exist. Use the selected revision's own build entry points, ordered patch series,
configuration and hashes. Check [Linux upstream](../kernel/upstream),
[series](../kernel/series), [manifest](../kernel/files.sha256), and the
[separate U-Boot source pin](../u-boot/README.md). Do not substitute a rolling
upstream master tree.

## 4. Follow the build stages

Verify the first three independently. Continue integrated stages only with
the needed local inputs. Success at one stage does not prove the next.

| Step | Work | Public entry and expected output |
| --- | --- | --- |
| 1 | Linux public preview | [Build](build.md) or [native tablet build](tablet-build.md): Image, preview DTB, matching modules |
| 2 | Independent BM01 | [U-Boot guide](../u-boot/README.md): host checks, AArch64 ELF, menu preview, [control DTB and local carrier inputs](../reproduce/loader/README.md) |
| 3 | Minimal ARM64 NixOS | [Build guide](build.md) stage 2 and [customizable NixOS](../nixos/reproducible/README.md): toplevel and raw ext4 root |
| 4 | Daily Linux, composite DT and external modules | [Local build](local-build.md) and [local stock](../reproduce/stock/README.md), [board source](../reproduce/board-inputs/README.md): matching daily kernel, board DTB, early and late modules |
| 5 | Stage 1 | [Stage 1 recipe](../stage1/README.md): paired initramfs and local cmdline; read-only firmware slot check |
| 6 | Deployed loader, rescue and complete desktop | [Workflow index](../reproduce/README.md) and [full-system inventory](full-build.md): local inputs and acceptance boundaries |
| 7 | Offline Linux volume | [Volume packer](../tools/volume.py): ordinary 64 MiB ext4 file, four-file checksums and readback |

The minimal NixOS example lacks desktop, account credentials, remote access
and automatic hardware services; it is not an installer. The integrated
desktop requires a matching local NixOS configuration, legal local inputs
and account initialization. Record the actual system generation and closure,
not a guessed store path.

## 5. Local input inventory

Read [full-system inputs](full-build.md) and the [firmware map](firmware.md).
The project maintains its Linux DTS/DTSI sources; stock DTS extraction is
not required for the public preview. Stock device trees are reference
evidence for hardware wiring and firmware contracts, not replacements for
the adapted Linux DTB or U-Boot control FDT.

Daily integration needs matching GPU, Iris, radio, touch and DSP firmware,
board calibration, PCM40 protection inputs, the specified composite Linux
base DTB, a device-specific BM01 selection record, complete desktop
configuration and system pairing records. Record each file's provenance,
board and firmware revision, relative runtime name, size, SHA-256, purpose,
license and verification status. List a missing dependency as a blocker
with the affected build stage. Do not substitute another board's files,
guess protection coefficients, remove validation, or reuse another
unit's identity, calibration or credentials. Keep private inputs and build
outputs outside the repository.

### 5.1 Mandatory per-device check: ARMd / UFS power handoff

Even for the same YLP-W00 VB model, do not assume that stock firmware hands
the tablet to ARMd with the development unit's rail state. Firmware revision,
cold/warm boot and runtime power management may change it. A second unit was
reported to show L4G configured for 912 mV in Android but with
`state=disabled` and `num_users=0`, unlike the enabled rail observed during early Linux diagnostics on the
development unit, before enabling the UFS host or PHY. Its actual VRM/PMIC state at ARMd entry
has not yet been established. Neither a physically disabled rail nor a
firmware-version cause follows from the Android observation alone.

**Measure first; do not copy the development unit's initial state.**

1. Record the target model, hardware revision, stock firmware version, boot
   route and UFS state. With existing authorized root, collect read-only
   Android regulator summaries or individual regulator names, voltage,
   mode, enable state and user counts, plus UFS runtime PM state if available.
   Android runtime samples are not ARMd entry samples. A zero user count
   is not proof that the aggregated physical supply is off.
2. Check stock device-tree phandles for the UFS host and QMP PHY supplies,
   parent dependencies, electrical constraints and Command DB resource
   mappings. At ARMd/U-Boot entry, after establishing the necessary read path and
   **before changing the relevant supply state**, record this boot's raw
   RPMh ACTIVE VRM VOLT/EN/MODE (only fields valid to read in that state)
   and SPMI PMIC enable, ready and voltage-code readings. Record the first failing stage, address,
   actual and expected values, and return code. Do not substitute Android
   samples for entry evidence.

| Supply purpose | Development-unit reference resource | Reference VRM base | Reference voltage |
| --- | --- | --- | --- |
| UFS VCCQ | L4D_E0 | `0x41700` | 1200 mV |
| UFS VCC | L17B_E0 | `0x42000` | 2504 mV |
| QMP vdda-phy | L4G_E0 | `0x42b00` | 912 mV |
| QMP vdda-pll (shared with M31) | L1D_E0 | `0x42700` | 1200 mV |

These are development-board references, not substitutes for target-device
wiring and constraints. L4G was read as `VOLT=0x80000390,
EN=0x80000001, MODE=0x80000007` on the development unit. The meaning of
bit 31 remains unconfirmed; do not interpret it as exclusive ownership.

**Locate and adapt the responsible code.** In the
[U-Boot UFS patch](../u-boot/patches/0003-ylp-sm8850-ufs-host.patch),
`drivers/ufs/ylp_power.c` assumes an already enabled supply at RAILS
(`sample()`), PHY_SUPPLIERS (G4 mode check), and QMP_POWER
(`ylp_power_qmp()` → `hold(G4)`). The current `hold()` has no
cold-enable branch. A mismatch can return `-EPROTO` even before
QMP_POWER. Do not just change a comparison constant, bypass
`sample()`, forge readiness or report unverified success.

- If the supply is already enabled and valid at target entry, preserve
  the inherited-power path, acquire this consumer's own RPMh reference
  and verify completion and PMIC readiness.
- If a valid disabled entry state is confirmed, add a state-dependent
  cold-enable path consistently across all three stages, not only in
  `hold()`. Verify the L4G/S7G dependency, shared consumers and board
  electrical constraints first. Set MODE, VOLT and EN in the
  target-validated sequence, await completion and read back stable
  power before initializing QMP. Same-value MODE=7 → VOLT=912 → EN=1
  requests succeeded on the development unit with power already on;
  that is **not** validation of a cold ramp on a second unit.
  Apply the same state-based reasoning to other supplies, without
  lowering or withdrawing another consumer's shared vote.
- For contradictory readbacks, resource/constraint mismatches or failed
  requests, retain the raw state and completed prefix; diagnose the
  specific provider or state-machine step. Do not guess voltages or
  blindly withdraw votes. Writing the root volume through another route
  does not repair loader power handoff.
- Update the target revision's U-Boot patch and affected file digest
  manifests and artifact pairing (see [contributing](../CONTRIBUTING.md)).
  Exercise enabled, valid-disabled, shared-rail, invalid-readback and
  failed-request cases offline; rebuild the matched BM01, control DTB and
  ARMd carrier. With owner authorization, test cold and warm boots on
  the target unit, QMP readiness, UFS link and read-only GPT access,
  followed by Linux handoff and root boot. Separate model results from
  physical acceptance. Do not modify ABL, EFISP, Gunyah or GPT. The
  current public sources do not establish cross-device hardware validation
  of this proposed cold-enable path.

## 6. Deliver paired artifacts and evidence

Record the project and upstream commits, toolchain, configuration, device
tree variant, Image, kernel notes, module ABI and matching module list,
initramfs, cmdline, root label, referenced NixOS system generation and
closure. Include hashes for all four boot-volume files and the complete ext4
file, filesystem and capacity checks, and readback results. Optional BM01
menu metadata is not cryptographic verification. Preserve the currently
running generation, all generations referenced by retained boot volumes,
and a known-good rollback artifact. Do not garbage-collect their store paths.

Offline validation checks builds and pairing with ordinary files and targeted
tests. Physical acceptance is separate: record the tested device, boot route,
display, touch, storage, audio/video, wireless, USB and suspend/resume results.
Manual Linux B selection and return to A have been tested. DisplayPort Alt Mode,
USB 10 Gbps and B2 rescue boot still need hardware tests. Flash remains disabled. See [hardware evidence](hardware.md)
and the actual receipts for the selected version.

## 7. Report the outcome

For each component distinguish **built / offline validated**, **hardware
accepted** (only with direct evidence), **unverified**, and **blocked by
missing inputs**. Give paths to generated files, hashes, revisions, relevant
test results, and precise missing ingredients.

If the request was an offline build, stop after the deliverables. Do not
automatically flash, change slots, reboot, or format anything. For manual
installation, the owner must separately verify the artifact-to-partition
mapping and their recovery route using [boot layout](boot-layout.md).
This repository does not contain a general one-click installation procedure.
