# Changelog

[Overview](README.md) · [中文导览](docs/zh-CN.md) · [Hardware evidence](docs/hardware.md) · [Source and patch history](docs/sources.md)

This log tracks source releases. Dates use UTC+8. See the
[hardware notes](docs/hardware.md) for the integrated tablet results.

## v0.1.3 · 2026-12-28

[Release](https://github.com/ydog0654/honor-ylp-linux/releases/tag/v0.1.3) ·
[Compare v0.1.2…v0.1.3](https://github.com/ydog0654/honor-ylp-linux/compare/v0.1.2...v0.1.3) ·
[Hardware evidence](docs/hardware.md#v013)

### Suspend and sensors

- Pair the FastRPC driver and the static sensor listener for hourly ADSP
  gyroscope calibration during s2idle. Process the known bounded calibration
  workload while suspended; retain the ordinary wake path for other requests.
- Preserve calibration updates in RAM and import them on normal service
  execution. Preserve the camera listener identity pairing.
- Add [patch 0101](kernel/0101-ylp-adsp-hourly.patch) and the matching
  [stage 1 source](stage1/pd/). The tested listener is reproducible with
  the pinned toolchain. The public kernel manifest lists 629 source entries.

### Actual tablet validation

- Daily Linux A: 65 min 10.18 s s2idle, 24 calibration requests, six groups,
  no ADSP-initiated wake or fallback; slept another 9 min 39 s after calibration.
- Power-key wake succeeded; Wi-Fi M3 and same-generation recovery with
  bidirectional traffic. Battery display 86% → 85%. The owner reports markedly
  faster wake; cause and exact latency are not isolated.
- One startup sensor service error and one post-resume battery-temperature
  read error remain separately recorded. No whole-system power or long-term
  reliability claim.

### Reproducible builds and documentation

- Include the bilingual [from-zero manual](docs/reproduce-from-zero.md),
  [Agent guide](docs/agent-guide.md), [local firmware/source references](reproduce/README.md),
  customizable [NixOS stage 2](nixos/reproducible/) and native tablet-build guide.
  Known independent reproduction gaps remain explicitly documented.
- Source only; no flashable images, proprietary firmware or unit-specific
  calibration and identity material are distributed.

### 中文摘要

修复 ADSP 每小时校准导致的异常亮屏唤醒；实机 65 分 10.18 秒连续挂起，
24 次校准请求覆盖六组，零 ADSP 主动唤醒，电源键恢复正常，Wi-Fi 同世代恢复。
机主主观反馈唤醒显著更快；未隔离原因或量化真实延迟。
新增源代码补丁、配对传感器服务与完整双语构建文档，仍为纯源码发布。

## v0.1.2 · 2026-12-28

[Release](https://github.com/ydog0654/honor-ylp-linux/releases/tag/v0.1.2) ·
[Compare v0.1.1…v0.1.2](https://github.com/ydog0654/honor-ylp-linux/compare/v0.1.1...v0.1.2) ·
[中文详细变更](#v012-中文详细变更) · [Hardware evidence](docs/hardware.md#v012)

This is a stability and efficiency release, not a new boot architecture.
The internal Linux integration advanced by 127 commits from the v0.1.1
kernel baseline. That count includes integration, corrections and reverts,
not 127 distinct bugs or 127 public patch files. The public release adds
three grouped patches (0098–0100) to the existing series: **99 patches,
42 board files and 627 matching source-manifest entries** in total.

### Wireless, PCIe and suspend

[Patch 0100](kernel/0100-ylp-wcn-standby.patch) ·
[Board tree](board/honor-ylp-w00-peach.dtsi) ·
[Sleep policy](docs/integration.md#wcn7861-sleep)

- Default to disconnected WCN7861 PDEV sleep during s2idle **on YLP-W00**.
  With no WoW triggers, the station may disconnect; the firmware must
  acknowledge PDEV suspend before the driver retains the PCIe link and
  enters device MHI M3. Restore M0 and wait for the matching PDEV resume
  event before resuming data interrupts. Reassociation is expected.
- Retain the original full-stop path (explicitly select
  `ath12k.pdev_sleep=N` with WoW triggers cleared); WoW is opt-in, and
  residency diagnostics remain off by default.
- Restore saved PCI state on aborted suspend, validate PM/config accesses,
  MHI state and reset completion, and sequence MSI and bus ownership
  through reset and resume. Reject inaccessible or already-lost links
  instead of declaring a transition successful.
- Preserve published MHI/QRTR DMA ownership across M3, serialize new
  publications with the handoff, and handle terminal/error states;
  avoid redundant cursor division and replenish consumed RX buffers
  even when an aggregate is incomplete.
- Validate HTC control lengths and distinguish ACK, NACK, send failure
  and missing response. Keep WoW teardown, MAC station housekeeping
  and wake interrupts paired with the active firmware generation.
  A valid WoW NACK is not evidence of L1.2 failure.
- Carry the existing RC0 80 µs L1SS power-on time through native board
  composition. No unproven L23 register probes are included; the
  full-stop L2 handshake remains a separate known issue.

### System power, memory and buses

[Patch 0098](kernel/0098-ylp-system-pm.patch)

| Subsystem | Changes |
| --- | --- |
| CPU idle / SCMI | Remove stale resume checks and redundant channel waits; keep forced idle samples out of governor feedback. Separate optional PSCI/residency observations from full diagnostics. |
| RPMh / interconnect / domains | Reuse batch storage and scalar votes, avoid redundant allocation and fixed-mask scans, update each port's QoS once, correct BWMON bandwidth units and shared-IRQ filtering, and avoid needless parent-domain locking. |
| DMA / IPC / IOMMU | Order GPI events and GLINK shared-memory accesses according to producer ownership; avoid redundant coherent unmap translations and synchronizations; batch completed-intent reclamation; avoid clearing APR receive storage before copying. |
| UFS | Serialize MCQ admission/accounting, derive queue depth from counters, check retained queues at Hibern8 resume, and resolve the variant's Hibern8 supplies directly. |
| USB-C / UCSI | Preserve connector state on failed reads, retire delayed partner checks on detach, unwind incomplete registration, publish source PDOs only after a full read, and apply role/power changes once per snapshot. |
| Thermal / PMIC | Program TSENS comparator windows as pairs, reuse the oldest CPU sample timestamp, group sensor fields, avoid needless cooling-state queries and poll the correct SPMI command channel. |

### Display, media and input

[Patch 0099](kernel/0099-ylp-media-input.patch) · [Pogo helper](pogo/auto.py)

| Subsystem | Changes |
| --- | --- |
| DPU / CABL | Eliminate redundant frame-completion work, empty interrupt/flush reads and empty wait-queue locks; program mixer sources in one pass, avoid unnecessary SSPP clock forcing, keep the CABL LUT out of ordinary CRTC copies and reconcile backlight readback. |
| Adreno / DRM memory | Order HFI responses against the producer index, preserve the next task's frequency hint at retirement, reuse fence samples, publish resident pages only after successful SG setup and reuse the active batch PM reference. |
| Iris | Require firmware INIT and complete idle acknowledgements before collapse, retain fixed interconnect votes during DDR updates, share QBUF runtime-PM ownership with submission, and unlink completed buffers directly. |
| Camera / capture | Pack CCI mode-table writes directly into queue words; validate the active MM3 capture period length. No new claim of camera calibration or external-display acceptance. |
| T174 / QSH / Pogo | Use the appropriate CRC and word-wise frame checks, reuse contact visit marks, preserve the first sensor report event, and reuse open sysfs files for Pogo sensor and display snapshots. |

### Audio and build pairing

- PCM40: wait for actual rendered completion before declaring the final
  full-period drain complete ([drain](kernel/pcm40/drain-rendered.patch)).
  Separate monitoring and playback request storage
  ([requests](kernel/pcm40/packets.patch)), build the monitor selector in
  place ([monitor](kernel/pcm40/monitor.patch)), and skip unchanged report
  copies ([snapshots](kernel/pcm40/scan-copy.patch)). The speaker protection
  policy and v0.1.1 volume curve remain in place.
- Pair the updated board fragment, complete kernel series, manifest and
  [local daily composition](tools/daily/compose.py). Keep the existing
  A/B boot-manager layout, fixed 165 Hz mode, CABL and desktop integration.
  The release remains source-only; private device inputs must be obtained
  locally as described in [full build](docs/full-build.md).

### Validation and known limits

- Offline: host and AArch64 policy replays, affected ARM64 objects and
  module builds, source manifest replay (99 patches/42 board files/627
  matching entries), PCM40/Pogo checks, and integrated DTB composition.
  The workstation volume was built and read back offline.
- Tablet: the opt-in PDEV precursor `473078a7` passed a 75.17 s
  battery-only suspend, PDEV ACK, MHI M3 and same-generation resume
  without L2 timeout in that cycle. Wi-Fi reassociated after approximately
  8.89 s and bidirectional traffic passed. The release changes the
  default selection and board eligibility; that change was checked offline
  at release time.
- Long-duration power, repeatability, actual PCIe L1.2 residency and
  whole-SoC SS3 residency are not established by this run. Earlier
  135 mW standby evidence predates PDEV. DP, USB 10 Gbps and the disabled
  camera flash retain their existing acceptance limits; see the
  [hardware status](docs/hardware.md).

## v0.1.1 · 2026-12-27

- Fix a Droidloom HEVC playback stall by deferring optional CAPTURE refills
  when the Surface pool is full. Preserve the driver's minimum queue depth.
- Publish the [nine Codec2 patches, source checksums, build recipe and
  regression tests](nixos/media/droidloom/). Android platform inputs are external.
- Ease the [internal speaker curve](nixos/media/speaker/) at low volume.
  Gain is unchanged from half travel through full scale. Include the LADSPA
  plugin and its regression test in the media build.
- Keep the v0.1.0 kernel, firmware requirements and boot layout unchanged.

## v0.1.0 · 2026-12-27

[First tagged source release](https://github.com/ydog0654/honor-ylp-linux/releases/tag/v0.1.0) for YLP-W00 VB. Integrated tablet builds
require [additional local inputs](docs/full-build.md).

- Publish the [daily build process](docs/local-build.md), including the
  combined board tree, 37 early modules, stage 1 and offline ext4 packer.
- Complete the driver audit and Iris/MSM changes in [0096 and 0097](docs/sources.md#v010).
  All 605 kernel manifest entries match the integrated port.
- Add [optional FFmpeg, mpv and Firefox recipes](nixos/media/iris/).
  Document [on-device video results and known suspend issues](docs/hardware.md#v010).
- Add the [camera desktop module](nixos/media/camera/) and
  [kernel patch 0095](kernel/0095-ylp-camera-experience.patch).
  Correct the fixed BGGR modes and landscape orientation. Document the
  [three-camera Snapshot test](docs/hardware.md#cameras), estimated
  image parameters and limits of the on-device results.

- Add a [persistent kernel workspace](docs/tablet-build.md) for native
  AArch64 and x86-64 cross builds. Reuse unchanged Kbuild and Pogo inputs,
  verify the public outputs and pass the joint profile's OTG selection to
  the device tree checks.

- Use one kernel source tree for normal use, sleep statistics and full
  tracing. Keep suspend results and recovery checks in all three builds.
- Start T174 input after the display manager and SSH, independently of
  unrelated network startup jobs.
- Reuse the GNOME Shell 51.1 binary and override only the brightness
  resource. Preserve the session `PATH` so Settings and other launchers
  can find their executables. See [desktop startup](docs/hardware.md#desktop-startup).

- Update [Iris Gen2 decoding](docs/sources.md#iris-gen2-decoding) for stream
  changes, reference buffer lifetime, seek and firmware error recovery.

- Preserve DSPP ownership and add paired content-adaptive backlight control.
  The [example configuration](nixos/configuration.nix) enables Medium
  automatically with GNOME. Set `services.ylp-cabl.enable = false;` to opt out.

- Organize first-time reader guidance, contribution instructions and
  current hardware evidence; retain the historical Chinese test records.
- Document the later PCM40 daily-volume boot/module-registration result
  without claiming that playback or rejection recovery was tested.

## 2026-12-26

- Publish the [driver audit series](docs/sources.md#board-driver-audit)
  through 0094 and the separate PCM40 bulk copy change. The Linux replay
  covers 93 patches and 598 source digests. Correct the external PCM40
  sleep patch offsets so Git and GNU patch reproduce the same sources.
- Pair the [optional MM5 playback fix](docs/build.md#optional-dp-audio)
  with PipeWire 1.6.12 so the microphone remains available without an
  external display. Check DP output state before suspend.
- Record the [integrated daily build](docs/hardware.md#december-26-daily-build),
  [post-root confirmation](docs/boot-layout.md#slot-checks-and-root-selection),
  connected suspend and wake, three-microphone capture and release,
  GLES, Iris, power measurements and the running Codec2 revision.

- Publish the [BM01 U-Boot manager](u-boot/README.md), button-driven
  Linux A/B selection, an optional [volume manifest](docs/boot-layout.md#optional-volume-manifest)
  and a reproducible host menu preview. The integrated device booted
  default A and passed basic menu interaction checks.
- Connect three-microphone speech processing to ordinary internal microphone
  recordings through a [passive PipeWire filter](docs/build.md#automatic-microphone-processing).
  The host replay covers automatic start and stop. The earlier tablet test
  used manual capture. The command-line tools remain available for diagnosis.
- Publish [patches 0084 to 0087](docs/sources.md#camera-audio-active-power-and-displayport),
  a [joint build profile](docs/build.md#joint-camera-and-audio-checks),
  standalone media sources and the separate PCM40 cancellation guard.
- Extend the [Linux and board sources](docs/sources.md) for three camera
  sensors, the main camera focus actuator and three-channel capture.
  Keep the flash disabled.
- Add DisplayPort Alt Mode support for video and stereo playback. The
  [external display path](docs/hardware.md#displayport-alt-mode) awaits
  device testing.
- Reduce redundant work in touch, sensor and Pogo processing and release
  an expired GPU frequency request. The [screen-on measurements](docs/hardware.md#screen-on-power-and-video)
  do not establish a net power saving.
- Record [separate hardware tests](docs/hardware.md#subsystem-tests)
  of RAW capture, software ISP, PipeWire, GNOME Snapshot, manually started
  microphone processing, V9 speaker playback and a version-specific
  Codec2 change. The original joint build `977e0c7f` was checked offline.

## 2026-12-25

- [Boot architecture and partition/image formats](docs/boot-layout.md)
  documented in English and Chinese.
  Source commit [4af3604](https://github.com/ydog0654/honor-ylp-linux/commit/4af36047986e714b98f30f4525cb78fec92af445).

## 2026-12-24

- Native s2idle, PMIC RTC, USB role management and UFS MCQ integration
  ([80da415](https://github.com/ydog0654/honor-ylp-linux/commit/80da415)).
- C-PHY timing alignment, scoped DSI diagnostics, SSPP ownership fix,
  and 165 Hz peak-bandwidth floor ([4d2c466](https://github.com/ydog0654/honor-ylp-linux/commit/4d2c466),
  [43a422c](https://github.com/ydog0654/honor-ylp-linux/commit/43a422c)).
- Optional dual-PHY OTG, filesystem and network storage support,
  driver-interface and NixOS handoff consolidation.
- ARM64 Waydroid/Droidloom kernel prerequisites, BPF JIT, IPv4/IPv6 policy
  routing, socket diagnostics and BPF traffic control.
- PCM40 supply sampling and controlled recovery after temperature
  rejection ([de4ac2d](https://github.com/ydog0654/honor-ylp-linux/commit/de4ac2dea0e1c8acba96209e3393d45d3cd92154)).
  The PCM40 card implementation is a separate integration dependency.

Integrated observations during this period: unplugged RTC wake and
overnight standby, 5 Gbps USB storage, 165 Hz desktop and owner-reported
Droidloom operation. Verification details and remaining work are in
[hardware.md](docs/hardware.md).

## 2026-12-22 to 23

- Rebase the kernel source export to Linux v7.4 final.
- Publish the independent U-Boot source port and offline verification.
- Display bandwidth, QoS, scanout stop-ordering, shared CTL and
  atomic-handoff fixes.
- Sensor reconnect, NixOS readiness and ambient-light integration helpers.

Earlier development and exact per-subsystem changes are recorded in
[the patch guide](docs/sources.md) and Git history.

## 中文索引

### v0.1.2 中文详细变更

[正式发布](https://github.com/ydog0654/honor-ylp-linux/releases/tag/v0.1.2) ·
[与 v0.1.1 对比](https://github.com/ydog0654/honor-ylp-linux/compare/v0.1.1...v0.1.2) ·
[硬件实测范围](docs/hardware.md#v012)

本版以稳定性和驱动效率为主，不更改启动架构。内部 Linux 从 v0.1.1 内核基线新增 **127 个提交**，包含修复、优化、整合和回退，不等同于 127 个独立 Bug。公开仓将最终源码差异整理为 **3 组新增补丁（0098–0100）**，完整源码序列共 99 份补丁、42 份板级文件，627 项文件摘要匹配。

| 调用链 | 本次修复与优化 | 对应源码 |
| --- | --- | --- |
| 无线待机 | YLP-W00 默认非保联 PDEV 挂起，等待固件真实 ACK 后进入 MHI M3，同代 M0 恢复并确认 PDEV resume 后再恢复数据 IRQ。允许断联重连；保留全停回退，WoW 和驻留诊断默认非启用。 | [0100](kernel/0100-ylp-wcn-standby.patch)、[策略](docs/integration.md#wcn7861-sleep) |
| PCIe / MHI / QRTR | 修复挂起中止时 PCI 配置恢复、配置读失败、MHI 状态与复位检查、MSI 顺序；M3 保留 DMA 归属和 QRTR 通道，避免未决请求与挂起交错，改善 RX 缓冲回收；RC0 80 µs 时序随组合板树保留。 | [0100](kernel/0100-ylp-wcn-standby.patch)、[板树](board/honor-ylp-w00-peach.dtsi) |
| CPU / 电源域 / 互联 | 移除过期 SCMI 检查与重复等待，修正 governor 统计；减少 RPMh 临时分配、重复 QoS 写入、空闲域锁竞争，修正 BWMON 单位与共享中断判断。 | [0098](kernel/0098-ylp-system-pm.patch) |
| IPC / DMA / IOMMU | 修正 GPI、GLINK 生产者与缓冲区归属的访问顺序，批量回收传输项，减少一致性 DMA 的重复转换、同步与 APR 缓冲预清零。 | [0098](kernel/0098-ylp-system-pm.patch) |
| UFS 存储 | MCQ 派发记账与队列深度一致化；Hibern8 恢复核对保留队列并复用变体供电引用。 | [0098](kernel/0098-ylp-system-pm.patch) |
| USB-C / 充电角色 | 修复状态读取失败导致缓存异常、拔出后的延迟检查及部分注册失败清理；完整读取后才发布供电能力，合并角色与电源状态更新。 | [0098](kernel/0098-ylp-system-pm.patch) |
| 温控 / PMIC | 成组配置 TSENS 字段和窗口，复用样本时间戳，减少无效温控查询并修正 SPMI 命令通道轮询。 | [0098](kernel/0098-ylp-system-pm.patch) |
| DPU / CABL 显示 | 去除重复帧完成工作、空闲 vblank 寄存器读取和空等待锁；合并 mixer 源配置，减少无条件 SSPP 时钟操作和 LUT 状态复制，校正背光回读。 | [0099](kernel/0099-ylp-media-input.patch) |
| Adreno GPU | 修正 HFI 响应顺序、任务接续调频提示及 SG 建立成功后才发布驻留页；复用 fence 与活动批次 PM 引用。 | [0099](kernel/0099-ylp-media-input.patch) |
| Iris 视频硬解 | 等待固件 INIT 和完整 idle 确认，保持变档时的必要带宽票，合并 QBUF 与 HFI 提交流程的 PM 引用，减少缓冲查找。 | [0099](kernel/0099-ylp-media-input.patch) |
| 摄像头 / 麦克风 | CCI 模式表直接生成队列字，避免中间复制；校验 MM3 活动采集周期长度。 | [0099](kernel/0099-ylp-media-input.patch) |
| 触控 / 传感器 / Pogo | 优化触控 CRC、帧校验和接触点标记，保留 QSH 首个事件；复用 Pogo 传感器与显示 sysfs 文件。 | [0099](kernel/0099-ylp-media-input.patch)、[Pogo](pogo/auto.py) |
| PCM40 扬声器 | 整周期尾包必须等 DSP 确认渲染后才结束排空；监控与播放请求分离、原地生成监控选择器、不重复写等值快照。原扬声器保护和 0.1.1 低音量曲线保留。 | [PCM40 补丁](kernel/pcm40/) |

**实机与离线范围：** 本机 PDEV 前置候选完成一次 75.17 秒拔线挂起，ACK、MHI M3、同代恢复正常，未见 L2 超时；Wi-Fi 约 8.89 秒重连且双向通信通过。正式版默认选择的变化经过离线回放和构建验证。源码重放、ARM64 定向检查、PCM40/Pogo 校验及组合 DTB 验证均已完成。实际 L1.2 驻留、整机 SS3 驻留及长时功耗仍待实测，不将离线效率改善折算为节电瓦数。全停的历史 L2 超时、DP、USB 10 Gbps 和闪光灯保留原有验证边界。

- 12 月 27 日发布 [v0.1.0](https://github.com/ydog0654/honor-ylp-linux/releases/tag/v0.1.0)。提供[日用配置、第一阶段和离线制卷入口](docs/local-build.md)，合入驱动审计修复和 Iris 视频优化。见[正式卷首启与视频实测](docs/hardware.md#v010)。

- 12 月 26 日同步[全板驱动审计](docs/sources.md#board-driver-audit)和 [MM3/MM5 共卡修正](docs/build.md#optional-dp-audio)。更新[切根后的启动确认](docs/boot-layout.zh-CN.md#槽位检查与根系统选择)、日用卷挂起恢复、硬解功耗与 Codec2 进程核对结果。
- 12 月 26 日发布 [BM01 启动管理器](docs/boot-layout.zh-CN.md#bm01-菜单)、版本清单和主机菜单预览。集成版默认 A 启动和菜单基本交互实测通过。
- 12 月 26 日增加[三麦自动录音处理](docs/build.md#automatic-microphone-processing)。主机验证自动启停，平板验证无外屏时的采集和释放。
- 12 月 26 日合入三摄、三麦、扬声器 V9、亮屏优化和 DP 外接显示相关适配。各项[实测范围](docs/zh-CN.md#2026-12-26-更新)分开记录，DP 仍待实机验收。
- 12 月 25 日：补充中英文启动链、分区与镜像格式。
- 12 月 24 日：原生 s2idle、RTC、双 PHY OTG、UFS MCQ、165 Hz 显示修正、Android 容器内核选项、文件系统及 PCM40 采样修正。
- 12 月 22–23 日：7.4 正式版、独立 U-Boot 源码移植、显示管线与传感器集成。

这里记录源码变更，不代表每个公开构建均已上板；实机状态以[硬件证据](docs/hardware.md)为准。
