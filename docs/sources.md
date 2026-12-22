# Linux source revisions and patch guide

[Overview](../README.md) · [Build](build.md) · [Hardware results](hardware.md) · [Licensing](../LICENSE.md)

The [U-Boot port](../u-boot/README.md) has a separate upstream pin,
patch series, build and verification record.

| Input | Revision |
| --- | --- |
| Linux v7.4 | `87b69755cfd30f028f8f8822a7f1ea88036f7d88` |
| Linux port main | `be599af2a8a6da1b919b5d4e2f8ad15eacb9d608` |
| Integration main at export | `f6ee8cd70988d037572de05c49754f74bc7bf21c` |
| Previous public snapshot | [ff2cf9b](https://github.com/ydog0654/honor-ylp-linux/tree/ff2cf9b53bdd81a0fbcb44a2554a27fa582de790) |

The two port hashes identify source snapshots in separate repositories.
Only the [upstream commit](../kernel/upstream) is needed to build this
export. The [series](../kernel/series) records the apply order, including
the historical gap before 0004. The order matters. Use the complete series
and the matching [board files](../board/) together.

## What changed

The base is the final Linux 7.4 release. Patch 0012 keeps the upstream
GPIO checks. Patch 0014 uses the upstream RPMh message encoding and
preserves the board's pre-off flush. Patch 0017 keeps the upstream
FastRPC interruption and deferred release paths together with QSH
listener wake protection, disconnect serialization and DMA setup.
The RPMh and FastRPC changes formerly split across 0001 and later
patches now appear in their respective subsystem patches.

Changes after 0013 are grouped by subsystem. The resulting source bytes
for every listed path match the Linux port revision above. The new device
tree fragments are copied with the board, outside the patch sequence.

| Patch | Area |
| --- | --- |
| [0014](../kernel/0014-ylp-resource-providers.patch) | RPMh, interconnect, clocks, power domains, regulator and IOMMU lifetime |
| [0015](../kernel/0015-ylp-idle-scmi-and-wake.patch) | Idle selection, SCMI, mailbox, interrupts, power key and watchdog |
| [0016](../kernel/0016-ylp-pmic-and-sensors.patch) | PMIC die temperature, sensor events, battery telemetry and service transitions |
| [0017](../kernel/0017-ylp-dsp-and-ipc.patch) | Remote processors, FastRPC, GLINK and QMI |
| [0018](../kernel/0018-ylp-refgen-phy-and-ufs.patch) | Shared REFGEN consumers, PHY power sequencing and UFS |
| [0019](../kernel/0019-ylp-usb.patch) | DWC3, gadget endpoints and USB networking |
| [0020](../kernel/0020-kaanapali-pcie0-pipe.patch) | Kaanapali PCIe0 PIPE memory controls from Qualcomm |
| [0021](../kernel/0021-ylp-pcie-mhi-and-radio.patch) | PCIe, MHI, ath12k, Bluetooth and radio sequencing |
| [0022](../kernel/0022-ylp-geni-and-input.patch) | GENI buses, DMA, Pogo event notifications and T174 touch |
| [0023](../kernel/0023-ylp-display-and-gpu.patch) | Display commits, DPU, dual DSI, panel, backlight and Adreno |
| [0024](../kernel/0024-ylp-audio.patch) | SoundWire, WCD, ALSA, DSP streams and deferred capture DMA cleanup |
| [0025](../kernel/0025-ylp-iris-and-vb2.patch) | Iris codecs, buffer accounting, timestamps and stream changes |

### Suspend changes

Patches 0026–0029 preserve the individual changes from the tested
kernel. Their normal and error paths have offline coverage. The tablet
returned from one connected cycle on [each integrated build](hardware.md).

| Patch | Behavior |
| --- | --- |
| [0026](../kernel/0026-ylp-gic-idle-result.patch) | Distinguish a GIC idle rejection from a failure to restore interrupt state. |
| [0027](../kernel/0027-ylp-spmi-wake.patch) | Reconcile a failed child unmask before enabling wake on the parent. |
| [0028](../kernel/0028-ylp-ufs-mx-recovery.patch) | Verify the MX vote before unwinding UFS parking. Keep Hibern8 if the prerequisite remains uncertain. |
| [0029](../kernel/0029-ylp-psci-result.patch) | Retain system-level PSCI results across idle iterations so a later iteration cannot hide the outcome. |

### Display changes

The [integrated display run](hardware.md#dual-dsi-display) covered both
refresh rates and the return to 120 Hz through patch 0037. Patches 0038–0049
have offline coverage only. Apply the following patches in order.

| Patch | Behavior |
| --- | --- |
| [0030](../kernel/0030-ylp-plane-bandwidth.patch) | Include chroma traffic for planar 4:2:0 and P010 without changing SSPP format encoding. |
| [0031](../kernel/0031-ylp-icc-votes.patch) | Round average votes up and derive the Kaanapali peak request from aggregate demand per memory channel. |
| [0032](../kernel/0032-ylp-landscape-qos.patch) | Select landscape SAFE and scaler CREQ independently. |
| [0033](../kernel/0033-ylp-video-prefetch.patch) | Start bonded video fetch in vertical blanking and preserve the first front porch line. |
| [0034](../kernel/0034-ylp-display-errors.patch) | Report the interface on underrun and the DSI host error status. |
| [0035](../kernel/0035-ylp-display-reporting.patch) | Report accepted ICC votes, QoS settings and fetch positions with rate limits. |
| [0036](../kernel/0036-ylp-bonded-stop.patch) | Request both timing stops and wait on the master before either side resets the shared display pipeline. |
| [0037](../kernel/0037-ylp-idle-underrun.patch) | Keep underrun callbacks during video idle and remove them at full stop. |
| [0038](../kernel/0038-ylp-shared-flush.patch) | Submit a single shared video CTL flush for both halves of the panel. |
| [0039](../kernel/0039-ylp-shared-cleanup.patch) | Reset and latch the bonded display teardown once. Report reset errors. |
| [0040](../kernel/0040-ylp-video-irq.patch) | Preserve IRQ callback ownership on registration and removal errors. |
| [0041](../kernel/0041-ylp-underrun-sample.patch) | Correlate underruns with interrupt samples and the last master flush. |
| [0042](../kernel/0042-ylp-stop-status.patch) | Check that both timing engines stopped before disconnecting the shared path. |
| [0043](../kernel/0043-ylp-idle-vsync.patch) | Require the master VSYNC interrupt before submitting a new frame after idle. |
| [0044](../kernel/0044-ylp-frame-retire.patch) | Retire an outstanding frame when stopping after a lost final vblank. |
| [0045](../kernel/0045-ylp-vblank-owner.patch) | Balance DRM vblank references across delayed work and CRTC detach. |
| [0046](../kernel/0046-ylp-vbif-remap.patch) | Refresh VBIF priority mappings when a virtual plane changes its fetch pipe. |
| [0047](../kernel/0047-ylp-cursor-pending.patch) | Claim deferred cursor work atomically across CRTC locks. |
| [0048](../kernel/0048-ylp-atomic-handoff.patch) | Recheck late failures before state exchange and defer cursor work during the handoff. |
| [0049](../kernel/0049-ylp-video-overlap.patch) | Keep one pending master completion when a second shared flush overtakes a delayed IRQ. |

## Earlier layers

- **0001–0002** introduce the Linux port, device bindings and SoC DTS changes.
- **0004–0005** carry Xilin Wu's Iris timestamp and non-display picture
  handling. **0006** covers Pogo reinsertion.
- **0007–0008** address runtime power management and CPU policy restoration.
  **0009–0011** add SoCCP link reporting, idle policy and charge sync.
- **0012–0013** address SoundWire, LPI pin control, bandwidth monitor IRQs,
  wake key timing, SCMI response time and redundant DPU DSC flushes.

[Credits](../kernel/CREDITS) identify third-party work, including the
Kaanapali part of the PIPE change and Qualcomm Adreno and Iris fixes.
Original reviews apply to the corresponding upstream work. The
[previous README](https://github.com/ydog0654/honor-ylp-linux/blob/4c5e8daf145bb95cf51e7c39ba7df6243b5cfd88/README.md)
preserves details of earlier tests and their original limits.

## Public verification

A clean replay with `git apply --whitespace=error` matched all
[448 SHA-256 entries](../kernel/files.sha256). Both the normal and
`YLP_TRACE=1` ARM64 configurations passed `check`, including the base
and dual-radio DT checks. The complete `drivers/gpu/drm/msm/` directory
built in both configurations. All six host test scripts passed.

The [previous build record](https://github.com/ydog0654/honor-ylp-linux/blob/ff2cf9b53bdd81a0fbcb44a2554a27fa582de790/docs/sources.md#public-verification)
contains the earlier full kernel and module build, image hashes and NixOS
evaluation. This update did not repeat that full build, boot a VM or deploy
the public tree to a tablet.
