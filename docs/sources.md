# Linux source revisions and patch guide

[Overview](../README.md) · [Build](build.md) · [Hardware results](hardware.md) · [Licensing](../LICENSE.md)

The [U-Boot port](../u-boot/README.md) has a separate upstream pin,
patch series, build and verification record.

| Input | Revision |
| --- | --- |
| Linux v7.4-rc6 | `292ac9b693fa0ccb541abb54c60a8507507ce364` |
| Linux port main | `714522e97f6f545dfd961f3eb20f3681a86ec67e` |
| Integration main at export | `6fb9105fa628b5419693fb62be2d9dc1839db99c` |
| Previous public snapshot | [4c5e8da](https://github.com/ydog0654/honor-ylp-linux/tree/4c5e8daf145bb95cf51e7c39ba7df6243b5cfd88) |

The two port hashes identify source snapshots in separate repositories.
Only the [upstream commit](../kernel/upstream) is needed to build this
export. The [series](../kernel/series) records the apply order, including
the historical gap before 0004. The order matters. Use the complete series
and the matching [board files](../board/) together.

## What changed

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

The four final patches preserve the individual changes from the tested
kernel. Their normal and error paths have offline coverage. The tablet
observations are limited to [one connected cycle](hardware.md#suspend-and-wake).

| Patch | Behavior |
| --- | --- |
| [0026](../kernel/0026-ylp-gic-idle-result.patch) | Distinguish a GIC idle rejection from a failure to restore interrupt state. |
| [0027](../kernel/0027-ylp-spmi-wake.patch) | Reconcile a failed child unmask before enabling wake on the parent. |
| [0028](../kernel/0028-ylp-ufs-mx-recovery.patch) | Verify the MX vote before unwinding UFS parking. Keep Hibern8 if the prerequisite remains uncertain. |
| [0029](../kernel/0029-ylp-psci-result.patch) | Retain system-level PSCI results across idle iterations so a later iteration cannot hide the outcome. |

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

The clean source replay used `git apply --whitespace=error` and checked
[445 SHA-256 entries](../kernel/files.sha256). Both the normal and
`YLP_TRACE=1` configurations completed `check` and `full`, including both
DT compositions and external modules. The two resolved configurations
differed only in `CONFIG_YLP_SLEEP_TRACE`. The six host test scripts passed.
The minimal NixOS root filesystem was evaluated. This export has no
root filesystem build, full schema sweep, QEMU boot or tablet deployment
result.

The image and DTB hashes below identify one local build with the pinned
shell. The source manifest is the comparison to use before building.

| Public output | SHA-256 |
| --- | --- |
| Normal `.config` | `9a3956e62fee966575abfa43fb57771c992e1a35620750cfb18abb0e85236829` |
| Normal ARM64 `Image` | `bda960cce6c4614f4ff21e530b53b5989882ca872a386164ab976b2083d8e7db` |
| Base DTB in both builds | `2a83629b064d91b282bcf8fc582b8143200bc7a28969ab255146a4a94a2ff138` |
