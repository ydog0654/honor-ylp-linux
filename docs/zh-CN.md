# 荣耀 MagicPad 3 Pro 主线 Linux 适配

[English](../README.md) · [快速开始](getting-started.md#中文快速开始) · [硬件状态](hardware.md) · [启动链与分区](boot-layout.zh-CN.md) · [贡献指南](../CONTRIBUTING.md#中文) · [更新记录](../CHANGELOG.md)

**YLP-W00 VB · SM8850P · Linux v7.4 · ARM64 · 源码预览**

本项目为独立社区适配，并非荣耀官方项目。公开仓提供内核补丁、设备树、独立 U-Boot 移植、Pogo 键盘与触控板支持及最小 NixOS 第二阶段示例。

**本仓不提供可直接刷入的镜像。** 实机日用系统采用另外集成的引导封装、组合设备树、第一阶段早期用户态、固件、校准及完整桌面环境。公开基础设备树保留继承的帧缓冲，默认关闭原生显示、PCIe0 和 ADSP。请勿把公开构建产物直接替换实机启动文件。

## 当前功能概览

[GNOME 亮度模块](../nixos/desktop/brightness.nix)默认启用 Medium 内容自适应背光（CABL），可用 `services.ylp-cabl.enable = false;` 关闭。集成系统在 165 Hz、亮度请求 1052/4095 的静态桌面实测整机节电 0.350 W（7.65%），机主未发现画面异常。收益随内容和亮度变化。最小预览系统不加载该桌面模块。

以下为 2026-12-24 同一台 YLP-W00 VB 集成系统的实机结果：

- NixOS 已能从原生 UFS 启动，MCQ 和挂起恢复有实测。
- 3200×2136 原生双 DSI 显示、120/165 Hz、Wayland 硬件加速。
- 触控、Pogo 键盘与触控板、无线、扬声器、双声道录音和视频硬解。
- USB-C 双角色，NCM 外设模式及 USB Host U 盘 5 Gbps 链路已实测（并非吞吐量）。
- 拔线 s2idle 唤醒成功，过夜 7 小时 15 分钟掉电 2 个百分点，按约 49 Wh 名义容量估算平均 135 mW。
- 机主确认集成版 Droidloom 实机测试通过。

最新 PCM40 温度采样修复已确认模块加载及声卡注册；实际播放和自然故障恢复尚未单独验收。
目前主要缺口仍为摄像头、第三麦克风及空间降噪、DP 外接显示；显示稳定性、睡眠重复性、USB 兼容性及其他限制见[统一硬件状态与实测证据](hardware.md#latest-integrated-daily-use-results-2026-12-24)。

## 从哪里开始

| 目的 | 阅读 |
| --- | --- |
| 第一次接触项目 | [快速开始](getting-started.md#中文快速开始) |
| 构建内核及选择 USB、容器、文件系统配置 | [构建步骤](build.md) |
| 理解分区、镜像格式和 Linux 如何被引导 | [启动链与分区](boot-layout.zh-CN.md) |
| 单独构建引导器 | [U-Boot](../u-boot/README.md) |
| 板级驱动、设备树与 NixOS 服务 | [集成说明](integration.md) · [补丁与版本](sources.md) |
| 核对历史实验过程 | [中文历史验收记录](history.zh-CN.md) |
| 报告问题或提交补丁 | [贡献指南](../CONTRIBUTING.md#中文) |
| 查看更新 | [更新记录](../CHANGELOG.md) |

## 许可与分发

[许可说明](../LICENSE.md)和[来源记录](../kernel/CREDITS)区分各目录和第三方补丁的授权。仓库不分发未获分发授权的原厂文件、专有校准数据或完整部署镜像。
