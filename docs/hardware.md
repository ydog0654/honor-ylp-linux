# What ran on the tablet

[Overview](../README.md) · [Getting started](getting-started.md) · [Build scope](build.md) · [Integration](integration.md) · [Patch guide](sources.md) · [中文历史回执](history.zh-CN.md)

## Latest integrated daily-use results (2026-12-25)

This is the current hardware-status reference for the integrated
YLP-W00 VB system. The public source preview has offline verification only.
Results below refer to one device, with the appropriate private
boot integration, device tree, firmware, modules and userspace.

| Area | Observed on the integrated device | Remaining limits |
| --- | --- | --- |
| Boot and storage | NixOS from UFS; MCQ and post-suspend storage recovery. | Public preview is not a deployable boot image; separate public U-Boot ELF not boot-tested. |
| Display and GPU | Native dual-DSI 3200 × 2136 at 120/165 Hz and hardware-accelerated Wayland. | [165 Hz fix](#165-hz-peak-bandwidth) followed by no further artifacts reported in daily use; root cause and long-term reliability not established. |
| Touch and Pogo | Touchscreen, keyboard and touchpad function. | Escape does not respond; separate pen pressure/hover not supported. |
| Wi-Fi, Bluetooth and sensors | Wireless traffic, Bluetooth and motion/light sensing demonstrated. | Reconnection and automatic brightness not fully validated; desktop auto-rotation not implemented. |
| Audio and media | Speaker playback, stereo microphone capture and hardware video decode demonstrated on earlier integrated builds. | Capture level, third microphone, spatial noise reduction, general analog headset route, and latest PCM40 recovery behavior. |
| USB-C | NCM peripheral at 480 Mbps; USB 3.0 storage enumerated at 5000 Mbps, partitions/labels visible and mounted. | USB 2 path error at insertion; USB 2-only Host, both orientations, reconnect/role changes and 10 Gbps not fully validated. No DP Alt Mode. |
| Power and suspend | [Battery-only wake](#battery-only-resume) and overnight suspend succeeded; about 135 mW average estimated from the battery gauge. | Exact wake failure mechanism, deep-resource state and repeatability remain open. Peak charge negotiation not characterized. |
| Android apps | Owner confirmed an integrated Droidloom test passed. | Android userspace not packaged here; GPU/media coverage and resident power not independently measured. |
| Cameras | No working capture pipeline established. | Front/rear/macro cameras and flash remain development work. |
| Backlight efficiency | Manual brightness and [Medium CABL](integration.md#optional-desktop-sources) demonstrated. | Savings vary with content. Brightness restoration across different saved levels needs further testing. |

The latest recorded daily kernel is Linux 7.4, port revision
`d9832d7e8`, with the 165 Hz peak-bandwidth change and matching board
tree and modules. It also includes ARM64 BPF JIT, IPv4/IPv6 policy
routing, socket diagnostics and BPF traffic control. The USB number above
is the negotiated link rate, not measured transfer throughput; no Gen 2
test device was available.

### Desktop startup

On 2026-12-25 the integrated kernel booted with detailed sleep statistics
disabled. The image readback, kernel configuration and 37 modules matched
the build. The earlier overnight power measurement used a different build.

An unrelated network service delayed the graphical target on a previous
boot. Touch started streaming at 17.46 s. With the revised dependencies,
T174 streamed at 5.94 s and the login shell started at 6.50 s, even as the
network service retried. These times describe two boots on the same tablet.

Both the greeter and desktop loaded the brightness resource. An early
service override also replaced `PATH`. Restoring the session path in a
GIO comparison increased visible launchers from 11 to 31, including
Settings. The published drop-in only sets the resource override. The
corrected system generation passed configuration and resource checks;
the desktop launcher count after reboot was not independently verified.

### PCM40 sampling update

A later daily-volume build on 2026-12-24 retained the same Image, DTB
and command line, replacing only the PCM40 module and associated checksum
manifest in the initramfs. The integrated system booted, the running module
Build ID matched the supplied module, and the YLPSpk40 sound card registered
with no latched fault. No playback or failure was deliberately triggered.
The [sampling and recovery changes](integration.md#optional-desktop-sources)
have offline coverage; the new build's actual speaker playback and response
to a naturally occurring temperature-read rejection remain to be validated.

The following sections retain individual historical test results. A limitation
reported in an earlier snapshot should be read in the context of that build,
not as a replacement for the current table.

## 165 Hz peak bandwidth

[Patch 0079](../kernel/0079-ylp-165-peak.patch) sets a minimum peak
request of 2,500,000 kB/s on the shared display memory path when the
YLP 165 Hz mode has nonzero fetch demand. The average bandwidth calculation,
pipe allocation and clock policy are unchanged.

On an integrated YLP-W00 VB build, the desktop switched from 165 to 120 Hz
and back. Both interfaces completed the first flush after each switch.
The full-screen AB/IB requests were 4,066,100/1,588,320 kB/s at 120 Hz
and 5,519,924/2,500,000 kB/s at 165 Hz. A higher request of
6,403,111/2,501,216 kB/s also passed through. These are software requests.
The logs show two rectangles on SSPP 9 and an additional AR24 plane on 10.

The owner saw no corrupt frame during the short two-rate test. No video
underrun or DSI error appeared in the sampled log through 164.90 seconds
of uptime. Logging is rate limited. The owner later reported no further
artifacts in daily use. The exact cause of earlier artifacts, worst-case
service latency and power cost remain open. The public preview
itself was tested offline.

## Battery-only resume

On 2026-12-24 a YLP-W00 VB running the **integrated** Linux 7.4 port
`35646d12b` and NixOS returned from one unplugged RTC test. This run used
the full tablet device tree, firmware, speaker support and GNOME desktop.
The public preview has offline verification only.

| Stage | Evidence from the same boot |
| --- | --- |
| Before suspend | A 90-second alarm was armed before unplug. No Type-C partner remained. The USB controller spent at least 4.304 s runtime suspended and both PCM streams were closed. The owner then suspended once from GNOME. |
| Entry | The standard systemd 262.2 service requested `freeze`. Linux recorded one s2idle entry and exit, one idle loop and one successful DRV2 flush on CPU5. |
| Requests | The AP recorded SLEEP words `0x20004000` for MC0 and SH0 and `0x60004000` for SN0. Each had X=1, Y=0. The last word also carried the commit bit. These are AP commands. Remote votes and final firmware aggregation were unavailable. |
| Return | CPU5 returned successfully from PSCI `0x0200c354` (SS3). CPU0 returned first from state `0x4`, about 310 µs earlier. APSS recorded one closed interval of 64.599822 s. Linux counted about 64.605 s asleep. The alarm interval included the time spent unplugging and using the menu. |
| Wake | The screen lit before reconnection. The RTC alarm IRQ and RTC wakeup count each advanced by one. The power key counters were unchanged. The PCIe root port wakeup count also advanced by one, and Linux did not identify a unique wake IRQ. |
| Recovery | System and device resume returned success. PCM40 advanced once. The first 4 KiB UFS read completed via MCQ with one completion interrupt and no fault. PCIe reported an L2 timeout at `0x12` and recovered at Gen3 ×2. Wi-Fi was up. Both display interfaces logged underruns before entry and after return. |

The preceding build already retained the USB domains, applied the QUP
active/wake floor and skipped both SoCCP `0x0f` notifications. Its screen
stayed black after the alarm deadline. No same-cycle log survived to show
whether a CPU returned. The only kernel change for the successful trial
was [the AP sleep bandwidth floor](sources.md#native-power-management).
This comparison cannot establish which resource was necessary. The CX,
DDR and AOSD records were inactive. Neither their physical state nor
overnight energy use can be inferred from the APSS interval.

### Overnight standby

The owner subsequently suspended the unplugged integrated tablet on
2026-12-24 and woke it after **7 h 15 min**. The displayed battery charge
fell from **83% to 81%**. Assuming approximately 49 Wh nominal battery
energy, this is an estimated average of **135 mW** (0.98 Wh / 7.25 h).
This is a gauge-based estimate from one run, not a direct instrument
measurement or proof of CX/DDR residency. The interval between readings
does not establish uninterrupted deep sleep; intervening wakes and the
final wake source were not recorded. Integer battery reporting limits
the precision. A further roughly 2.5-hour suspend showed no change
in the displayed percentage; that does not imply zero power draw.
Repeatability over different conditions remains to be established.

Earlier integrated builds also returned from two USB-connected cycles.
The power key and RTC runs recorded 82.190066 s and 74.999254 s of APSS
residency respectively. Those builds used an earlier userspace writer.
The dual-PHY peripheral connected at 480 Mbps in either orientation.
The [later Host test](#latest-integrated-daily-use-results-2026-12-25)
established 5 Gbps mass-storage enumeration.

## Dual DSI display

The tablet observations below predate [patches 0073–0076](sources.md#display-timing-and-pipe-ownership).
The [later integrated test](#165-hz-peak-bandwidth) included those patches. For intermittent corruption
during active scanout, compare both underrun counters within one continuous
enable interval. Re-enabling a physical encoder resets its counter.
An underrun alone cannot identify DDR as the cause.

On 2026-12-23 the owner accepted a 3200 × 2136 display run on the integrated
YLP-W00 VB with [display patches 0030–0037](sources.md#display-changes).
The desktop selected 165 Hz after startup. The owner returned to 120 Hz.
The public base device tree still uses the inherited framebuffer.

| Mode | Scanout | Average / peak ICC vote (kB/s) | Extra fetch lines per interface | Fetch start |
| --- | --- | --- | --- | --- |
| 120 Hz at startup | XR24 | 4066100 / 1588320 | 42 | 1774481 |
| 165 Hz | XR30 | 5519924 / 2156220 | 14 | 1307057 |
| 120 Hz on return | XR30 | 4066100 / 1588320 | 42 | 1774481 |

The single memory path received the higher vote before the first switch
and the lower vote after both interfaces completed the return. Both halves
used SAFE 0xfff0 and DANGER 0xffff. These values describe driver requests.
The peak calculation uses four channels and assumes 64% efficiency.
Neither actual DDR latency nor FIFO occupancy was measured.

With the first six patches, both interfaces reported an underrun during
the switch. The owner also saw corruption at a steady 165 Hz without a
matching error report. Video idle could then mask underruns. Patches 0036 and 0037
defer shared teardown until the master stop wait finishes and keep
underrun reporting active while video scans during idle.

The owner saw no corruption in the follow-up run. The kernel log through
74.94 seconds contained no display underruns, DSI errors or display commit
timeouts. About 44 seconds elapsed at 165 Hz. The run did not isolate the
cause of the earlier artifacts or establish long-term reliability.

Later in that boot, each interface recorded 13 underruns at a steady
165 Hz. The last recorded underrun preceded the observed System Monitor
process. The counters stayed unchanged during the next observation on the
Resources tab. The owner also reported artifacts during screen blanking.
Those observations do not identify a trigger or a count of corrupted frames.

[Display patches 0038–0049](sources.md#display-changes) have targeted offline
coverage. Their specific timing cases remain unverified on hardware. On the integration tree, host and AArch64 user-mode tests
exercised extracted driver functions with simulated registers and interrupts.
Delaying a cursor timer across a state swap produced three mismatches across
three constructed cases before the handoff fix and none afterwards.
With a delayed VSYNC and a second shared flush, the master pending count
after the last latch fell from one to zero. Neither sequence was traced
on the tablet. The cause of the observed artifacts remains open.

## Linux 7.4 · 2026-12-22

The integrated tablet used the earlier Linux port revision `7c13f432e`, a composed
DTB, private firmware and an existing desktop. The public base DTB leaves
several devices disabled. These measurements apply only to the integrated
system on one YLP-W00 VB.

| Area | Observation | Limit |
| --- | --- | --- |
| Sensors | A clean service stop removed the four IIO devices. Restart reused the resident FastRPC channel and restored all four. Acceleration, angular velocity and ambient light samples advanced. | The generated systemd unit ran on the existing boot. The next NixOS generation has yet to boot. |
| Ambient light | The QSH raw reading scaled by 0.001 yielded values from 0 to 8 lux. The proxy identified the sensor on an isolated bus. | The bus lacked PolicyKit. Continuous desktop readings and automatic brightness remain unverified. |
| Audio | Six seconds of stereo capture at 48 kHz produced 288,000 frames. Playback completed and both PCM devices closed. | The recorder exited with status 1 at the expected byte count. Capture quality remains open. |
| Video | Firefox used the Iris decoder. Later the picture froze while audio continued. The interrupt count stopped and runtime power management reported suspended. Playback recovered in the same decoder process and interrupts advanced again. | The cause remains open. This observation does not isolate the kernel, FFmpeg or Firefox. |
| USB-connected sleep | CPU7 returned zero from PSCI state `0x0200c354`. APSS recorded 97.287388 seconds. The display, touch, keyboard and Wi-Fi returned. | PCIe reported an L2 entry timeout before the Gen3 ×2 link returned. Battery-only wake was not tested. |

## Fifth integration run · 2026-12-21

The owner accepted this batch on one YLP-W00 VB. Two quality issues remain
open. The integrated system used Linux port `714522e97` based on v7.4-rc6,
a composed device tree, firmware, stage 1, additional modules and an existing
NixOS desktop. The desktop kept its own FFmpeg and Firefox builds. **The
public preview has only been built and checked offline.**

The run covered 28 scenarios in 45 steps. Eighteen steps have the intended
measurement, 23 have partial evidence and four track the two quality issues.
These are counts of test steps. They do not measure a driver pass rate.

| Area | Observation | Limit |
| --- | --- | --- |
| Boot and services | The tablet booted the selected NixOS generation. The running kernel and DT wiring matched the intended build. All 18 tracked service units and 37 expected modules were present. | Directed reboot only. A power-off cold start was outside this run. |
| CPU and temperature | Eight CPUs online, both frequency domains changed rates. The PMIC ADC and first readings from 57 thermal zones were visible. | No sustained thermal or calibration test. |
| UFS | Four direct reads of the same immutable file on the live root filesystem, each two 4 KiB blocks, matched buffered reads. Samples included first use after resume and both playback windows. | No raw device writes. That run covered connected recovery only. |
| USB and charging | USB NCM returned after wake. The battery service acknowledged 14 of 14 configuration transfers. Battery level, temperature, current and voltage were readable. | No independent ACM data test, charger negotiation or discharge comparison. |
| Wi-Fi | Tablet-originated traffic over Wi-Fi delivered 48 MiB in each direction, including four 2 MiB exchanges and a 40 MiB stream. Payloads matched before and after sleep and during playback. USB NCM carried control only. | PCIe L2 entry timed out. See below. |
| Bluetooth | The owner used a paired device, disconnected, reconnected and used it again after wake. | It was deliberately disconnected before browser sampling. Sustained concurrent Bluetooth use remains unmeasured. |
| Display, GPU and touch | The desktop ran at 3200 × 2136 and 120 Hz. The static lock screen lit without input. Touch worked on the first attempt. GPU runtime suspend returned after playback. | Three single-frame artifacts. No dedicated 165 Hz run or capture of a late first-frame completion. |
| Pogo | Keyboard and touchpad worked after removal and reattachment. The first key and touchpad worked after the connected sleep cycle. | Cover open throughout the sleep test. |
| Sensors | Tilt and light changes were visible. The first post-wake samples for acceleration, gyro and light were each less than 130 ms old. | No new Hall transition. |
| Audio | Both WCD links attached. Left and right tones, short cues and playback worked before and after wake. Both captures produced 288,000 stereo frames at 48 kHz, signed 16-bit. Streams closed and protection stayed clear. | Voice was audible but quiet or unclear on both playbacks. |
| Video | 336 decoded frames matched software references. H.264 and HEVC encoding each produced 24 frames checked by software decoding. Iris returned to runtime suspend. | Short clips only. |
| Browser | Firefox playback, seeking, pause and resume, fullscreen and post-wake playback worked. Browser decoding and rendering activity were sampled in two windows of about 60 and 34 seconds. | The public NixOS example omits the desktop and its media builds. |

The decode comparison used 24 frames per codec and format before sleep
and again after wake. NV12 covered H.264, HEVC, VP9 and AV1. P010 covered
HEVC, VP9 and AV1. The encode check compared dimensions, frame order and
color regions, allowing for lossy encoding.

## Suspend and wake

The following measurements are from the fifth run on v7.4-rc6.

**USB connected, Pogo attached, cover open** — one `s2idle` cycle returned
on the power key. CPU4 requested PSCI state `0x0200c354` and returned zero.
The APSS counter advanced by 1,003,156,320 ticks at 19.2 MHz, or
**52.247725 seconds**. Linux accounted for about 52.253 seconds asleep.
These readings belong to the same cycle. The static lock screen, first input,
storage, Wi-Fi and media checks above followed the wake.

**PCIe** — the controller reported an L2 entry timeout at LTSSM `0x12`.
The link then returned at Gen3 ×2, firmware became ready, the messaging
channel bound and traffic passed. The timeout remains recorded. ASPM L1.2
was configured. No L1.2 entry or dwell time was measured in this test.

**Battery only, issue 003** — an earlier integrated build failed to wake
after unplugging. There was no same-cycle return or residency record to
establish its depth. The fifth run did not repeat that test.
[Four patches](sources.md#suspend-changes) improve error handling and
reporting. A [later run](#battery-only-resume) recovered on battery. Reliability remains open.
Neither successful screen-on nor a suspend counter alone can establish
a deepest-state return. The optional SoCCP `0x0f` notification stayed off.

## Historical quality issues and remaining work

- **Single-frame corruption (historical).** Earlier runs saw isolated
  artifacts during idle, volume adjustment and screen blanking. The
  subsequent timing, pipe-ownership and peak-bandwidth fixes improved the
  situation; no further artifact was reported in the latest daily observation.
  The exact cause and long-term reliability are not proven.
- **Microphone level.** Two six-second recordings produced the expected byte
  count. Speech remained quiet or unclear. The next comparison is routing,
  gain and channel mapping. The sample count alone cannot establish voice
  quality. Third-microphone routing and spatial noise reduction remain open.
  Recordings were discarded.

## Other limits

Normal stop and cleanup are separate from forced device removal. Forced
teardown of active USB, display, GPU and video paths remains unsupported
when shutdown cannot be confirmed. The early CPU restore error path lacks a
validated fallback. There was no destructive error injection or extended
stress soak. The overnight battery observation above is separate from
the historical fifth-run measurements.

The current integration does not provide a camera pipeline, independent
pen pressure or hover, automatic desktop rotation, a general analog headset
route, DisplayPort Alt Mode or a complete Linux-controlled fast-charge policy.
The owner observed different charging power using different chargers at
roughly 80% charge; peak fast-charge capability has not been characterized.
Content-adaptive backlight remains a future optimization.
Iris handles memory-to-memory video and does not establish camera support.
