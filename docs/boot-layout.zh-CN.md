# 启动链、分区与镜像格式

[English](boot-layout.md) · [项目导览](zh-CN.md) · [构建](build.md) · [U-Boot 源码](../u-boot/README.md)

本文说明截至 2026-12-25 的 YLP-W00 VB（SM8850P）集成 NixOS 启动结构，**不是刷机教程或可直接安装的发布包**。公开仓是源码预览，缺少实际部署用的引导封装、完整第一阶段、私有固件/校准和日用桌面闭包。

## 正常启动链

```text
原厂启动固件（ABL → 现有 EFISP；保留 Gunyah）
  -> boot_a：板级 ARMd + U-Boot 开发引导器
     Android boot image v4 封装，在 ARM64 EL1 Guest 中执行
  -> recovery_a：独立 ext4 启动卷（U-Boot 自己的 UFS 驱动读取）
     /Image                 ARM64 Linux 内核
     /board.dtb             同版实际 Linux 板级设备树
     /initramfs.cpio.gz     同版外置第一阶段早期用户态
     /cmdline               Linux 命令行及配对系统选择
  -> Linux：自己初始化 UFS，先在 RAM 中运行 initramfs
  -> userdata：卷标 YLP-ROOTFS 的持久 ext4 根盘
     switch_root 到配套的 NixOS system generation → systemd / 桌面
```

当前实机 DEV19 独立引导器已经验证从 recovery_a 读四件套并启动持久 NixOS 根盘。
普通换核更新 recovery_a，不必重写 boot_a 或重装 userdata。
U-Boot 控制树和 Linux 实际板树是不同资产：前者用于引导器本身，后者随固件当次内存信息交接 Linux，不能互换。
U-Boot 与 Linux 分别拥有 UFS 驱动，不使用 kexec，不走 GRUB。

注意：公开的 U-Boot 移植 ELF 只验证了源码重放、链接和主机读测试，不是实机使用的 DEV19 封装，也未进行该 ELF 的实机试启。

## 五个目标分区

使用现有 GPT 分区，不重新分区。容量来自已核 YLP-W00 VB 布局；其他实物须核对自己的实际分区名与容量，不用固定 /dev/sdX、GUID 或 userdata 大小套用。

| 分区 | 格式与容量 | 作用及当前实现边界 |
| --- | --- | --- |
| `boot_a` | Android boot image v4 容器，分区 96 MiB | 当前固定 ARMd + U-Boot 开发引导器。读 recovery_a 后启动 Linux；不是日用 Linux 的 Image，也不是 ext4 或 EFI 系统分区。 |
| `recovery_a` | 裸 ext4 文件系统镜像，分区 64 MiB；已验卷为 4 KiB 块、无 journal | 当前主用 Linux 启动卷。根目录包含 Image、board.dtb、initramfs.cpio.gz、cmdline。在已集成设备上取代原 Android Recovery 的内容；它不是 Android boot image 或 Recovery ramdisk。 |
| `userdata` | 单一裸 ext4，卷标 `YLP-ROOTFS`，容量依存储版本 | 持久 NixOS 根文件系统、Nix Store、系统代、home 和个人数据。原 Android 用户数据格式不同，迁移会清除旧内容；根盘不包含新的 GPT 或 ESP。 |
| `boot_b` | Android boot image v4 容器，分区 96 MiB | 独立 RAM 救援 Linux（内建 initramfs）的目标。历史集成 B1 已取得 RAM 根和 NCM SSH 的启动回执，但当次实际取件槽和完整存储维护/回退没有全部确认；日用换核不写它。新设备不能假定已经安装 B1 或自动回退可用。 |
| `recovery_b` | 现有 64 MiB 分区；规划为另一裸 ext4 启动卷 | 将来保存上一版已验证的成套启动文件，供 U-Boot 选择。双 recovery 选择尚未验收实现，日用更新不写此分区。实际内容以设备本身为准；原厂 Recovery 是 Android v4 容器，不能把原始 B 卷当作已建立的 ext4 备用卷。 |

Android 固件的 A/B 启动槽，与未来 U-Boot 手动/试启选择 recovery_a/b 是不同机制，切换固件 B 槽不等于选择第二份日用内核。
保留 ABL、EFISP、Gunyah、GPT 和所有非目标分区；安装迁移前离机备份必要数据、保留同板可验证恢复路径。本仓不提供解锁、修改校验策略、分区迁移或刷写器。

## 各个文件是什么

| 文件 | 格式 / 内容 | 对应位置 |
| --- | --- | --- |
| 公开构建的 `u-boot` ELF | AArch64 引导器可执行文件 | 是后续板级封装的输入，不能直接作为 boot_a 镜像。 |
| 实机集成引导器的 `boot.img` | 包含匹配 ARMd 与 U-Boot 的 Android v4 封装 | 配对的 boot_a；本仓不提供成品。 |
| `arch/arm64/boot/Image` | 裸 ARM64 Linux 内核 | recovery_a 文件系统内的 /Image，不是单独可刷 Android boot/recovery 的文件。 |
| Linux 板级 DTB | 生效的内核设备树 | recovery_a 内的 /board.dtb；不等于 U-Boot control DTB，也不等于公开基础 DTB。 |
| `initramfs.cpio.gz` | gzip 压缩的 CPIO，第一阶段 PID 1、模块、固件及切根逻辑 | recovery_a 内的同名文件，不是 ext4 镜像。 |
| `cmdline` | 单行文本，匹配启动参数与 NixOS 系统代 | recovery_a 内同名文件；实际设备参数不是通用默认值。 |
| `recovery_a.ext4` | 完整裸 ext4 卷，内部无新分区表 | 已集成机 recovery_a 的镜像格式，私有交付产物。 |
| `rootfs.ext4` | 裸 ext4 根盘，包含配套系统闭包 | userdata；公开最小 stage 2 示例仅供构建参考，不可独立引导且不是日用 GNOME 完整镜像。 |

2026-12-24 的实配日用 recovery_a 卷：整卷 64 MiB（67,108,864 B），Image 24.78 MiB、initramfs.cpio.gz 31.54 MiB、board.dtb 0.13 MiB、cmdline 312 B。
现有 DEV19 引导器文档中的单文件上限分别是 Image 与 initramfs 各 32 MiB、board.dtb 256 KiB、cmdline 1～1535 字节（单行）。还必须满足整卷容量及 ext4 元数据余量。这是该引导器版本的契约，不是 Linux 的普遍限制。所有启动件、内核配置、模块、NixOS 系统代须配对；相同 release 字符串并不能证明构建一致。

## 公开仓实际上能构建什么

- [Linux 源码构建](build.md)：生成预览内核、选定模块和 DTB，不包含日用配对的完整第一阶段与私有输入。
- [U-Boot 源码构建](../u-boot/README.md)：生成独立移植 ELF，不能直接替代 boot.img。
- [NixOS 最小示例](../nixos/)：有合适 builder 时可生成 ARM64 最小 stage 2 闭包及 ext4 根镜像，不包含完整日用桌面、凭据或第一阶段引导。
- 完整实机集成仍需要适配的引导封装、本地合法取得的固件、板级输入、配对配置和救援准备。本仓不分发原厂私有二进制或镜像，见[许可说明](../LICENSE.md)。

可在主机上只读检查自己生成的普通文件，例如 file、e2fsck -fn、只读 debugfs（均对离线文件，不在挂载中的实机根盘操作），并核对同一批构建产物的 SHA-256。
切勿看到文件名带 Image、boot.img 或 ext4 就直接刷入设备。本仓当前是可复现开发资料，不是傻瓜式首次安装包。
