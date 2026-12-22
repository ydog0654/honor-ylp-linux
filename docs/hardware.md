# What ran on the tablet

[Overview](../README.md) · [Build scope](build.md) · [Integration](integration.md) · [Patch guide](sources.md)

## Dual DSI display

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

[Display patches 0038–0049](sources.md#display-changes) have offline
coverage only. On the integration tree, host and AArch64 user-mode tests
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
| UFS | Four direct reads of the same immutable file on the live root filesystem, each two 4 KiB blocks, matched buffered reads. Samples included first use after resume and both playback windows. | No raw device writes. Battery-only recovery remains open. |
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
reporting. The cause and reliability of unplugged wake remain unknown.
Neither successful screen-on nor a suspend counter alone can establish
a deepest-state return. The optional SoCCP `0x0f` notification stayed off.

## Open quality issues

- **Single-frame corruption.** The owner saw one bad frame while idle, one
  during a volume change and one at the last frame before lock-screen blanking.
  A similar symptom predates this build. There is no matching frame-level
  record to pinpoint composition, scanout or backlight timing.
- **Microphone level.** Two six-second recordings produced the expected byte
  count. Speech remained quiet or unclear. The next comparison is routing,
  gain and channel mapping. The sample count alone cannot establish voice
  quality. Recordings were discarded.

## Other limits

Normal stop and cleanup are separate from forced device removal. Forced
teardown of active USB, display, GPU and video paths remains unsupported
when shutdown cannot be confirmed. The early CPU restore error path lacks a
validated fallback. There was no destructive error injection, extended
soak, overnight standby or battery-life measurement.

The current integration does not provide a camera pipeline, independent
pen pressure or hover, automatic desktop rotation, a general analog headset
route, Linux-controlled fast charging, UCSI or DisplayPort Alt Mode.
Iris handles memory-to-memory video and does not establish camera support.
