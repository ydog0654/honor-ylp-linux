# BM01 本地构建与独立 RAM 诊断

[English](README.md) · [U-Boot 源码构建](../../u-boot/README.md) ·
[从零复刻](../../docs/reproduce-from-zero.zh-CN.md) · [分区说明](../../docs/boot-layout.zh-CN.md)

本文工具只在主机上处理普通文件。已提供同版控制 DTB、目标机本地配对数据、
BM01 待签名载荷、实验 RAM 诊断档案的构建入口。**不是可直接刷入的镜像。**
无真实设备或分区访问，不修改验证、安全状态或固件，不提供写盘命令。
完整可验证的外层封装、授权签名和独立恢复路径仍须单独满足。

## 1. 重建 BM01 的 control.dtb

[control/](control/) 中四件项目历史板树源文件来自 B1/B2 与已验收 BM01
使用的旧版板树（内部源版本 `3f9b0cb4357a2de048630d1371eed340b7f44378`）。
其余 30 件 include 依赖与公开 Linux v7.4 固定版本逐件一致，直接由公开上游
取得；不是从某一设备导出的私有材料。保留三件标明 BSD-3-Clause
的文件许可与声明；保留 reserved-memory 文件的内核默认 GPL-2.0-only
条款，不额外宣称 BSD 许可。

从仓库根目录，在固定 `nix-shell --pure shell.nix` 下运行：

```sh
# LINUX_GIT 包含 kernel/upstream 指定提交；CONTROL_WORK 为新的主机目录。
bash reproduce/loader/build-control.sh "$LINUX_GIT" "$CONTROL_WORK"
```

生成 `$CONTROL_WORK/control.dtb`，**115784 字节**，
SHA-256 为 `73e334e1a4bac68b90044e064a41f1900158e8fd971e88eb90d7fa21c64c3ff8`。
已实际在公开固定 Nix shell 从零编译，与集成 BM01/B2 控制树逐字节一致。
脚本在摘要不同时停止。不能替换为当前的 Linux 日用板树或其他设备板树。

## 2. 本机配对与 BM01 待签名载荷

从机主自己的、合法授权取得的设备备份中保存 6 个物理 UFS LU 的原始主 GPT
普通记录，私有目录中分别命名为 `lun0-primary.bin` 至 `lun5-primary.bin`。
见[设备信息及备份要求](../../docs/reproduce-from-zero.zh-CN.md#1-接手时收集什么)、
[stage1 输入](../../stage1/README.md)。每个记录为 4096 字节逻辑块 LBA0、
LBA1 和完整主 GPT entry array；本版所支持 512 GB 布局如下：

| 物理 LU | GPT entries 页数 | 记录字节数 |
| --- | ---: | ---: |
| 0 | 3 | 20480 |
| 1 | 1 | 12288 |
| 2 | 1 | 12288 |
| 3 | 1 | 12288 |
| 4 | 4 | 24576 |
| 5 | 1 | 12288 |

其他容量或固件可能不同。应独立核对目标机主备 GPT、LUN、真实容量及启动前提，
脚本只核验本布局的主 GPT CRC、唯一 GUID、分区位置、范围及无重叠；
不能证明当前固件成功位、备 GPT 一致性。不匹配则停止，不为通过检查而更改分区。
绝不能混用其他设备记录。

```sh
# 在固定 shell 下，使用实际绝对路径。输出目录必须新建，父目录已存在且不在 Git 内。
python3 -B reproduce/loader/bm01.py layout "$RECORDS" "$PAIR"
```

生成私有 `layout.sha256`、`etc/userdata.sha256`、
`etc/userdata.range`（512 字节扇区）、`userdata.partuuid`、`bm01.sha256`
及 `selection.bin`。与 stage1 的 GPT/根盘配对共用前三件，还需
新建根盘的实际文件系统身份、真实 NixOS 闭包、同次模块等。
记录仅用于 BM01 的 Linux A 默认选择，不修改固件状态。

先按[既有公开构建入口](../../u-boot/README.md)构建精确版 U-Boot，去调试信息后的
ELF 必须符合该页面固定摘要。随后：

```sh
python3 -B reproduce/loader/bm01.py payload \
  "$RECORDS" "$PAIR" "$UBOOT_OBJ/u-boot" "$CONTROL_WORK/control.dtb" "$OUT"
```

校验 6 个主 GPT 布局与选择记录和 stage1 配对、ELF 及重定位运行时副本、
控制树摘要。新生成 2 MiB `ARMd`、标准 Android v4 待签名
`android-v4.payload` 以及 `SHA256SUMS`，并做普通文件回读。
**不会生成最终 `boot_a.img`。** 最终引导镜像须具备有效、经平台授权的
签名封装和独立恢复路径；本工具不更改或取消验证。不具备该前提时仅完成本地
中间产物构建，停止部署。摘要不代表设备授权；不分享包含本机配对记录的载荷。

已验收：合成 GPT 正常、7 种异常（CRC、几何/长度、目标缺失、重叠等）、
已有输出拒绝、stage1 不配对拒绝，实际固定版 U-Boot ELF 与新编控制树的
完整中间载荷生成与回读。主机复现：

```sh
python3 -B reproduce/loader/test-bm01.py
python3 -B reproduce/loader/test-bm01.py "$UBOOT_OBJ/u-boot" "$CONTROL_WORK/control.dtb"
```

## 3. 独立救援 B2 的现状和剩余工作

BM01 的 Rescue 菜单读取 `boot_b`（96 MiB）的独立 Android v4 载荷，
[第六个 U-Boot 补丁](../../u-boot/patches/0006-ylp-boot-manager.patch) 中有
头格式、ARM64 Image、RAM 救援标志检查。救援路径传原始 HLOS FDT，
与 Linux A/B 正常路径不同；独立救援内核要有自身兼容板树交接、固定命令行及
内建 initramfs。不能把日用 Image 直接替代独立救援。

历史 B2 尚未通过独立的实机启动验收。其已知内部来源与复现边界：

| 组成 | 来源和边界 |
| --- | --- |
| 历史救援内核 | 私有旧版 Linux 7.4-rc6 `3f9b0cb4357a2de048630d1371eed340b7f44378`，上游祖先 `292ac9b693fa0ccb541abb54c60a8507507ce364`，并非公开 v7.4 的同一输入。包含 43 件历史源码差异、专用 HLOS 交接实现及配置，需单独审核并公开其适合发布的源文件及固定构建。 |
| 历史内建控制 DTB | 已按第 1 节补齐并完成逐字节复现。 |
| B1/B2 内建 RAM 用户态 | B1 内部项目版本 `99b85ced14f510931d4b197194e0c98e2f2e61fd` 的原 `nixos/rootfs/rescue`，B2 在其档案上添加 e2fsprogs 1.47.4、只读卷检查及独立报告。旧档案含原机布局绑定和公钥；需改为从公开依赖和目标机自己的本地记录构建，不能直接复制旧档案。 |
| 已有离线验证 | 已核对内建控制树、initramfs 及同版 PHY 模块；通用无盘虚拟机不代表实机 B2 验收。最终授权封装仍须独立满足。 |

为下一步开发新救援内核，已提供最小 **实验 RAM 诊断档案** 的可构建入口，
打印 RAM 根、内核版本、挂载表及分区发现；不启动网络或交互 shell，不进行
存储挂载、日志回放、修复。它是新的独立内核开发输入，**不是历史 B2，
也不是可以写入 boot_b 的文件**。

```sh
# 在 ARM64 builder 或已正确设置的构建环境：
busybox=$(nix-build stage1/runtime.nix --no-out-link -A busybox)
# 在固定 shell 中：
python3 -B reproduce/loader/ram-diagnostic.py "$busybox/bin/busybox" "$RESCUE_WORK"
```

复用公开 stage1 确定性 newc 编码器，验证静态 AArch64 BusyBox、init 语法及
普通文件回读。实际使用固定 BusyBox 独立构建两次，摘要一致。
后续须先完成经审核的 HLOS 至控制树交接，且为新救援内核同次生成配置、
内建 RAM 档案及检查；不能用日用内核冒充。设备启动、NCM/SSH、存储发现与
独立恢复尚未得到证明。不得单独部署该档案。

因此，完整 B2 板级内核及授权的最终封装仍是公开完整首装的实际缺口。
不提供任何绕过安全检查、私有密钥、原厂二进制或设备专属身份记录。
