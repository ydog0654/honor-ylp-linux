# 从零复刻 YLP-W00 Linux / NixOS：Agent 实施手册

[English](reproduce-from-zero.md) · [Agent 主指南](agent-guide.zh-CN.md) · [完整依赖表](full-build.zh-CN.md) · [原厂文件映射](firmware.md)

**先决条件：已解锁且已经具备自定义系统启动条件的 HONOR MagicPad 3 Pro YLP-W00 VB / SM8850P。Use at your own risk（风险自担）。迁移会清除原 userdata，务必保留备份与独立恢复路径。**

本手册的构建入口基于 v0.1.2，新增源码在原标签之后。固定可用快照：`89802242df41e2aaa5b2c988a2ac42abc3e91fec`；只浏览历史 v0.1.2 标签会缺少 reproduce/ 与 nixos/reproducible/。本页面向有权操作目标设备的机主及协助构建的 Agent。它描述完整架构、可执行的公开构建入口、每项本地输入的取得和核对方式、以及尚未公开复现的阶段。**不是一键安装器，也不是已经在任意新机器上验证过的首装流程。** 原厂 Android 数据在迁移中会丢失；安装前由机主备份并确定可用的恢复方案。

## 0. 构建环境与执行方式

主路线见[完整构建入口索引](../reproduce/README.md)。手册每个步骤给出实际输入位置、输出格式和验收标准，不要求使用某个 Agent 或照抄参考脚本。所有脚本都是离线源码参考，原厂输入和生成的镜像不入 Git。

- Windows：可用 7-Zip 查看支持的档案，PowerShell `Get-FileHash -Algorithm SHA256` 校验原件。EROFS、动态分区逻辑镜像、DTB、Linux、U-Boot、NixOS、ext4 构建建议用 WSL2/Linux 虚拟机或远程 Linux 构建机。
- macOS：可用 7-Zip/相应本地解包工具，`shasum -a 256` 核验普通文件；Android platform-tools 可用于设备官方支持的主机连接。编译和 ext4 制卷在 Linux 虚拟机或远程 Linux 主机处理。Apple Silicon 上的 ARM64 Linux 虚拟机构建 NixOS ARM64 用户态通常更直接；Intel Mac 需可信 ARM64 构建器或仿真。
- Linux：推荐固定版本的 Nix 工具链；其他兼容环境可用于离线提取和普通文件核验。x86-64 主机的 NixOS ARM64 构建仍需 ARM64 构建能力。

先准备以下工作区（变量指向用户自己的真实 ASCII 路径；示例不用维护者目录）：

```sh
git clone https://github.com/ydog0654/honor-ylp-linux.git
cd honor-ylp-linux
git switch --detach 89802242df41e2aaa5b2c988a2ac42abc3e91fec
git rev-parse HEAD
test -d reproduce/stock && test -d nixos/reproducible
```

目前已验的分区配对生成器按 512 GB 版六 LU 几何校验；其他容量即使型号相同也须先独立核对，不要为通过固定布局检查修改 GPT。

**不要提前刷写。** 完成每个检查点的产物再进入下一项；不能通过检查的输入先确认来源和格式，不为通过检查而改变原厂安全状态或伪造数据。

## 1. 接手时收集什么

先向机主收集非敏感选择；机主不知道的硬件信息通过自己的设备只读记录或原厂备份核实，不猜测。

| 项目 | 从哪里查 / 如何确定 |
| --- | --- |
| 型号、板级修订、容量、MagicOS 版本 | 设备信息、原厂关于本机、所持有的原厂包版本和设备树兼容串；记录是否确为 YLP-W00 VB、11.0.0.117 SP4 兼容输入 |
| 当前启动模式、固件槽、解锁及启动自定义系统的条件 | 设备提供的官方状态、当前引导器只读信息及历史验收；这些是机主准备的前提，不能以禁用检查替代 |
| 分区身份与几何 | 目标机六个 UFS LU 的主/备 GPT 只读记录、块设备清单、各分区的实际起止、逻辑/物理扇区尺寸与 PARTUUID；从自己设备保存，不复制维护者的记录 |
| 备份 | 原厂 boot/recovery 镜像及 GPT 记录、原厂分区文件系统备份、设备自身身份和校准、需要保留的个人数据；校验摘要，保留独立恢复路径 |
| 系统版本 | 选定 Git tag/完整 SHA、Linux/U-Boot 上游、Nixpkgs 固定版本；按 [sources](sources.md) 核对 |
| 系统选择 | 用户名、主机名、语言、时区、GNOME 或 minimal、网络（DHCP 或离线）、软件包；桌面用户的 SSH 公钥可选；第一阶段临时 NCM 诊断要求机主自己的 Ed25519 公钥。密码由机主在本地秘密输入，不发给 Agent，不进入 Git 或 Nix Store |
| 资源 | ARM64 原生构建或具备 ARM64 构建能力的主机，充足磁盘；内核、NixOS、虚拟机避免同时大量占用内存 |

在已经运行 Linux 的目标机上，`lsblk -o NAME,SIZE,LOG-SEC,PHY-SEC,PARTLABEL,PARTUUID,FSTYPE,LABEL,UUID,MOUNTPOINTS`、`findmnt /`、`uname -r` 和正在运行的 `/sys/kernel/notes` 可作为只读记录的一部分；旧系统或原厂在不同环境下设备节点会变化。不要把维护者的 /dev/sdX 编号、GUID、根盘容量、MAC、密码、SSH 密钥、校准值当成默认值。

## 2. 文件提取：先按原厂文件系统分类

准备合法取得的匹配原厂包或设备自己的原厂备份，原件只读保存；对原件和解包得到的普通文件分别做 SHA-256。不同打包方式可能是稀疏镜像、动态逻辑分区或已经展开的文件树。先用 `file` 识别格式，按对应格式在离线副本中解包；如果是动态分区容器，应先取得目标槽的逻辑 vendor 文件系统。仅在已经合法可读的输入上使用正常文件系统工具，不尝试绕过解密或认证。

已知 SP4 备份布局是 `images/modem_a.img`、`images/bluetooth_a.img`、`logical/slot-a/vendor_a.img`；名字以自己备份实际清单为准。modem/vendor 的 EROFS 可用 erofs-utils 的 `dump.erofs` 查看/导出单个文件；蓝牙镜像若可由 7-Zip 识别，可先列出档案再提取文件。例（只作用于已知的本地备份普通文件）：

```sh
file "$MODEM_IMAGE" "$VENDOR_IMAGE" "$BLUETOOTH_IMAGE"
# 以下仅对确认是 EROFS 的镜像使用：
dump.erofs --cat --path=/image/peach/amss20.bin "$MODEM_IMAGE" > "$PRIVATE/amss20.bin"
dump.erofs --cat --path=/firmware/vpu40_2v.mbn "$VENDOR_IMAGE" > "$PRIVATE/vpu40_2v.mbn"
# 先确认蓝牙镜像的文件清单，再按实际归档路径取对应文件。
7z l "$BLUETOOTH_IMAGE"
```

| 原厂位置（相对分区根） | 找什么 | 日用构建目标 |
| --- | --- | --- |
| vendor `/firmware/` | gen80200_aqe.fw、gen80200_gmu.bin、gen80200_sqe.fw、gen80200_zap.mbn、vpu40_2v.mbn | seed/firmware 下按 [5 项校验清单](../kernel/daily-firmware.sha256) 的相对路径整理；内建进 Image |
| modem `/image/peach/` | amss20.bin、aux_ucode20.elf、phy_ucode20.elf、qdss_trace_config_v2.cfg、regdb.bin、ylp_w10_bdwlan.elf | initramfs `ylp/firmware/ath12k/WCN7861/hw2.0/` |
| modem `/image/` | tmel_peach_20.elf；ADSP `adsp.mdt` 及分段、`adsp_dtb.mdt` 及分段 | 分别放 qca/ 与 qcom/kaanapali/ylp/；分段列表见[固件表](firmware.md) |
| bluetooth `/image/` | brhbtfw20、brhperifw20、brhperinv20 相关文件 | qca/，原厂 brhbtnv20.b34 不是调整后的 W00 输入，不能只改名 |
| vendor `/lib64/libafehalT174BJ3200.so` | 对已核实 SP4 的 HAL 取两段触摸固件 | ilitek/，见[确切偏移与长度](firmware.md#touch--触摸)，不要套用其他版本偏移 |
| vendor `/etc/sensors/`、目标机原厂 persist `/sensors/registry/`（系统运行时 `/mnt/vendor/persist/sensors/registry/`）、设备树 `/proc/device-tree/honor_sensor_info/product_name` | QSH 传感器配置、registry、产品标识；用机主自己的数据 | 私有 Sensors PD snapshot，`YLPSPD3` 格式由 [listener 源码](../stage1/pd/service.c) 定义；目标根盘的本地 registry 输入，不上传 |
| 原厂 DTB/DTS、板端运行时 FDT | 兼容串、板级地址、GPIO、供电、时钟、资源和接线 | 仅作为参考；项目维护的 Linux DTS/DTSI 在 [board/](../board/)；不等于日用组合 Linux DTB 或 U-Boot 控制 FDT |
| 合法公开来源 | wireless-regdb 的 regulatory.db 与配对签名；项目提供的两个音频拓扑构建入口 | 按[固件表](firmware.md)整理；签名及数据不可拆分 |

原厂蓝牙 NVM 不必索取维护者文件：在 Bluetooth 文件系统 `/image/brhbtnv20.b34` 与 `/image/hn_bt_rf_ylp_w00`，取本版原件：前者 14049 B、后者 6195 B；按原厂文本中的 234 条 Tag/Offset/Value 调整记录合成，校验最终 14049 B 和驱动固定摘要。规则、输入及输出摘要、可选参考实现见[本地提取](../reproduce/stock/README.md#2-factory-w00-bluetooth-nvm--w00-原厂射频表)。已用原厂真实镜像复现。

MACBT 使用目标设备自己原厂备份的 `images/oeminfo.img`，配合原厂 vendor 文件系统 `/lib64/libfacsignedapi_share.so`。从匹配 SP4 已验布局中的签名项和公钥整理成 813 B 私有记录；严格核对原备份、布局和厂商公钥，最终仍由原驱动按实际 UFS CID 验签。见[具体输入与本地处理方式](../reproduce/stock/README.md#5-owners-signed-macbt--本机原厂无线签名记录)，不生成新签名、不复制他人的记录。传感器配置及 registry 的 YLPSPD3 容器文件格式也在[同页](../reproduce/stock/README.md#4-owners-sensors-pd-snapshot--本机传感器快照)说明。

本项目的 [stage1/inputs.list](../stage1/inputs.list) 是 initramfs 文件名的精确要求；[完整依赖表](full-build.zh-CN.md) 列出其他本地输入。为每件记录：原厂版本、源分区/路径、文件大小、原件 SHA、取出后 SHA、目标相对路径、许可和对应功能。校验不一致时先排查版本、提取偏移、稀疏/容器格式；不要用同名其他板文件补齐。

**非纯固件输入：** [日用 Linux 基础 DTB 与 PCM40](../reproduce/board-inputs/README.md)（历史基础 DTB 已可按源码重建到完全相同摘要，PCM40 部分保护/校准输入须从合法本机资料生成）；[BM01 控制 DTB 和目标机选择记录](../reproduce/loader/README.zh-CN.md)（控制树已成功重建）；W00 调整后蓝牙 NVM、该机独立的合法无线身份记录、Sensors PD snapshot 和完整日用硬件服务组合。PCM40 不是从某个原厂 .so 直接改名得到的；不能猜测保护系数。如果无法取得匹配的任何一项，明确哪些功能/制卷阶段阻塞。公开固件表已覆盖可核实的 SP4 来源，但不能由此保证所有额外输入均可独立取得。

## 3. 四层产物不能混淆

| 层 | 输出 | 构建入口、要求 |
| --- | --- | --- |
| 1 · 引导器 | `boot_a` Android v4 96 MiB，ARMd + U-Boot BM01 | [U-Boot 源码](../u-boot/README.md)生成 ELF；[控制 FDT、分区配对和 ARMd 中间载荷](../reproduce/loader/README.zh-CN.md)有公开源码入口，外层有效授权封装仍需按目标机的支持方式准备 |
| 2 · 独立救援 | `boot_b` Android v4 96 MiB，独立 RAM 根 | 不应依赖 userdata；B2 救援实机入口仍未验收，[独立 RAM 诊断参考和 B2 空缺](../reproduce/loader/README.zh-CN.md)说明了重建条件。不能将未验收 B2 当唯一恢复路径 |
| 3 · Linux | `recovery_a` 和可选 `recovery_b`，各 64 MiB 无日志裸 ext4 | 通过[日用构建](local-build.md)编译并配对 Image、board.dtb、initramfs.cpio.gz、cmdline，[封装/回读工具](../tools/volume.py)产生普通文件 |
| 4 · 根盘 | `userdata`：带内部日志、4 KiB 块的裸 ext4，卷标 YLP-ROOTFS，尺寸以目标机为准 | 机主自己构建 NixOS 闭包、账户、桌面、软件、私有板级数据；系统代与第三层绑定 |

Linux A/B 是 BM01 菜单选择两份内核卷，**不是切换原厂活动槽**；同板已有 Linux A/B 手动试启、返回 A 记录。原厂 ABL/EFISP/Gunyah 和 GPT 保留，禁止以修改这些组件、分区表或安全检查来迁就候选。不需要复制别人几百 GB 的 userdata；另建本机根盘，再结合本机根盘身份配对 recovery 即可。未准备独立救援/回退、失败的原厂启动前提、缺失完整封装或身份不匹配时，不进入实机部署。

## 4. 构建 NixOS：让机主选择而不是克隆别人的配置

### 4.1 用户选择表

| 选项 | 建议及处理 |
| --- | --- |
| 用户名 / 主机名 | 用户决定，例如 `tabletuser` / `tablet`；普通 UID 1000、wheel/video/audio；**system.name 固定 ylp-w00** 与 stage1 选择器系统路径规范匹配，网络 hostname 可以不同 |
| 密码 | 必须由用户本地设置，GNOME 登录需要有效本地密码；禁止默认弱密码、空密码登录和明文写配置。用本地 root-only 密码哈希文件或受信任的离线账户初始化；不把密码/哈希放入 Nix Store、构建日志、仓库和公开镜像 |
| 桌面 | GNOME 为现有日用验收方向，minimal 可用于开发/救援；其他桌面可自行配置，不承诺板级亮度/会话联动已验收 |
| 语言/时区 | zh_CN.UTF-8 或 en_US.UTF-8，IANA 时区；中文可选 Noto CJK 字体、输入法等 |
| 网络 | DHCP / NetworkManager 或 offline；使用目标机自己的无线身份，保留 early NCM 交接，不将 USB gadget 当普通 WLAN 重配 |
| SSH | 可选用户自己的公钥；禁止复用维护者 host key、密码、私钥和地址。初装优先密钥登录，禁止 root 和密码 SSH 登录；私钥不上传 |
| 软件 | 用户选择浏览器、mpv/FFmpeg、编辑器、编译工具、输入法等。媒体硬解、三麦、六扬声器、Droidloom 属独立板级集成；普通软件包不能取代驱动与配套服务。Droidloom 不等于已安装 Android 容器 |

### 4.2 先构建可登录的 ARM64 用户态

**正式日用优先走新版 [NixOS 自定义配置构建入口](../nixos/reproducible/README.md)**，选 `profile.daily.example.json`（GNOME，按意愿选择软件），minimal 用 `profile.example.json` 作基础。从 owner profile 选择用户名、主机名、locale、时区、GNOME/minimal、网络、软件和可选公钥，生成本机根盘，然后只对新建的普通根盘文件初始化私有密码及本机板级数据。Agent 也可以按下面 Nix 示例逐步执行，不必强制使用脚本。

公开 `nixos/default.nix` 是**最小示例**（并非 GNOME 日用根盘）。按[构建指南](build.md)验证后，将自己的用户配置放在 Git 之外，采用同一发布版 `shell.nix` 的 Nixpkgs 固定输入。ARM64 可原生构建；x86_64 需要可信 ARM64 builder 或预先配置好的仿真环境。下面手工示例仅用于理解最小可登录闭包及其根盘构建；已有上面的完整日用参考时不要把这份示例当成等价替代。把该版公开 `nixos/` 源码复制到用户配置目录的 `board/`，保留用户可编辑配置。这份配置不得写入密码或密码哈希。

```nix
# owner-config.nix（仅示例；不用公开的无登录 appliance 配置）
{ lib, pkgs, ... }:
{
  imports = [
    ./board/hardware/ylp-w00.nix
    ./board/desktop/brightness.nix
  ];
  system.name = "ylp-w00";
  system.stateVersion = "26.11"; # 对应本版；不要随软件升级任意改
  boot.kexec.enable = false;
  fileSystems."/" = {
    device = "/dev/disk/by-label/YLP-ROOTFS";
    fsType = "ext4";
    noCheck = true;
  };
  networking.hostName = "tablet"; # 按用户选择
  networking.networkmanager.enable = true;
  networking.networkmanager.unmanaged = [ "driver:g_ether" "interface-name:usb*" ];
  networking.useDHCP = false;
  time.timeZone = "Asia/Shanghai";
  i18n.defaultLocale = "zh_CN.UTF-8";
  fonts.packages = [ pkgs.noto-fonts-cjk-sans ];
  users.allowNoPasswordLogin = false;
  users.mutableUsers = false;
  users.users.root.hashedPassword = "!";
  users.users.tabletuser = {
    isNormalUser = true;
    uid = 1000;
    extraGroups = [ "wheel" "video" "audio" "networkmanager" ];
    hashedPasswordFile = "/var/lib/ylp/user-password.hash";
  };
  services.displayManager.gdm.enable = true;
  services.desktopManager.gnome.enable = true;
  services.displayManager.gdm.autoSuspend = false;
  security.sudo.wheelNeedsPassword = true;
  services.openssh.enable = false; # 如需启用，另配置自己的公钥与登录限制
  # 不具备日用完整保护/挂起服务时，不启用挂起。
  systemd.sleep.settings.Sleep.AllowSuspend = false;
  systemd.sleep.settings.Sleep.AllowHibernation = false;
  environment.systemPackages = with pkgs; [ firefox mpv git vim ];
}
```

minimal 用户可去掉 GNOME、GDM、brightness 模块及桌面依赖，选用相应网络策略；选择了 offline 的用户在配置里关闭 NetworkManager 和 DHCP。 若开启 SSH，使用自己的**公钥**替换占位符，并为所选本机用户配置以下选项（与上面同一模块合并，不重复定义用户名）：

```nix
users.users.tabletuser.openssh.authorizedKeys.keys = [ "<机主自己的 Ed25519 公钥>" ];
services.openssh = {
  enable = true;
  settings = {
    PermitRootLogin = "no";
    PasswordAuthentication = false;
    KbdInteractiveAuthentication = false;
    AllowUsers = [ "tabletuser" ];
  };
};
```

本机密码由机主在受信任终端生成；例如 `umask 077; openssl passwd -6 > "$PRIVATE/user-password.hash"` 会交互式请求密码（PRIVATE 为已建立的机主私有目录）。不要传入命令行密码、打印哈希或共享该文件；随后按本节后面的根盘权限要求部署。所有用户配置均需独立求值并检查软件包支持 aarch64。下列一条表达式以已选项目源码路径为基准，按实际位置替换 `repo` 和 `owner`；保存为本地 `build-root.nix`。其中 owner 是实际 owner-config.nix 文件的绝对路径。

```nix
{ repo, owner, buildSystem ? builtins.currentSystem }:
let
  nixpkgs = (import (repo + "/shell.nix")).nixpkgsSource;
  system = import (nixpkgs + "/nixos/lib/eval-config.nix") {
    system = "aarch64-linux";
    modules = [ owner ];
  };
  top = system.config.system.build.toplevel;
  host = import nixpkgs { system = buildSystem; };
in {
  toplevel = top;
  rootfs = host.callPackage (nixpkgs + "/nixos/lib/make-ext4-fs.nix") {
    storePaths = [ top ];
    volumeLabel = "YLP-ROOTFS";
    populateImageCommands = ''
      cd files
      mkdir -p dev etc/nixos nix/var/nix/profiles proc run sbin sys tmp var/lib/ylp
      chmod 1777 tmp
      chmod 0700 var/lib/ylp
      touch etc/NIXOS
      ln -s ${top}/init init
      ln -s ${top}/init sbin/init
      ln -s ${top} nix/var/nix/profiles/system-1-link
      ln -s system-1-link nix/var/nix/profiles/system
      ln -s ${top} nix/var/nix/profiles/ylp-phase1-daily-square-1-link
      ln -s ylp-phase1-daily-square-1-link nix/var/nix/profiles/ylp-phase1-daily-square
      mkdir -p usr/local/lib/systemd/system-generators usr/local/lib/systemd/system
      ln -s /dev/null usr/local/lib/systemd/system-generators/systemd-gpt-auto-generator
      for unit in boot.mount boot.automount boot-efi.mount boot-efi.automount efi.mount efi.automount; do
        ln -s /dev/null "usr/local/lib/systemd/system/$unit"
      done
      install -m0644 ${owner} etc/nixos/configuration.nix
      cp -r ${repo + "/nixos"} etc/nixos/board
      chmod -R u+w etc/nixos/board
    '';
  };
}
```

```sh
# $REPO、$OWNER_CONFIG 为真实 ASCII 绝对路径（Nix path 参数而非字符串引号）
# 在尚无 board/ 的配置目录执行一次：cp -R "$REPO/nixos" "$(dirname "$OWNER_CONFIG")/board"
nix-build build-root.nix --arg repo "$REPO" --arg owner "$OWNER_CONFIG" -A toplevel --no-out-link
nix-build build-root.nix --arg repo "$REPO" --arg owner "$OWNER_CONFIG" -A rootfs --no-out-link
```

记录返回的真实 toplevel 路径和 `nix-store -qR` 闭包、Image 文件摘要。选择的软件或配置改变 store 路径时必须重新配对。用户在本地安全环境为**新建的离线根盘普通文件**初始化账户：由本人输入密码、生成哈希，存放为根盘内 `/var/lib/ylp/user-password.hash`，目录 root:root 0700、文件 root:root 0600；不要将哈希通过 build-root.nix、`environment.etc.*.text` 或 Nix 变量导入 Store。没本地密码的纯 SSH minimal 配置使用锁定密码及目标用户公钥；不可将这种配置标为能通过 GNOME 密码登录。离线根盘复制、账户文件写入和权限核查必须在目标机自己的普通文件上由机主完成。随后，在通用 ARM64 QEMU 或已授权的独立测试环境中验证实际用户（非维护者账户）能登录、软件能启动。通用 QEMU 不验证板上外设；根盘与 stage1 仍需按本页下一节配对。

### 4.3 从用户态示例到本板日用组合

完整用户态还需按 [板级集成](integration.md)、[媒体组件](../nixos/media/) 和 [硬件验收](hardware.md) 逐项配齐并验证：

- stage1 传递的 `/run/ylp`、同次模块清单/notes、NCM、共享 UART、touch、Pogo、QSH/ADSP 服务及按需启动。可复用的 [readiness 模块](../nixos/readiness/) 只是组件，radio.nix 仍需要匹配的 board startup 实现（不可随意补一份）。
- CABL、GNOME brightness adapter、ALSA UCM、PipeWire 声道和保护、三麦/摄像头、IIO；媒体组件的单独构建不代表完整日用服务已部署。保留 PCM40 硬件保护，不替换调校。
- 使用 [Iris 相关配方](../nixos/media/iris/) 实际确认硬解和 DMA-BUF；[Droidloom](../nixos/media/droidloom/README.md) 单独按匹配版本构建，不是默认 Android rootfs。
- 完整 66 个后期模块与 37 个早期模块、用户态和新内核使用同次构建记录。没有完整日用服务/保护和挂起验收前禁用自动挂起，不能因最小系统成功登录就宣布日用功能完成。

因此上面命令构建的是可定制 NixOS 用户态与离线根盘起点。真正从零复刻全功能日用仍需要 [完整依赖](full-build.zh-CN.md) 指明的未公开源码/板级输入；在它们补齐之前，把这一阶段标为部分完成，不声称可一键得到维护者的系统。

## 5. 根盘配对与封装顺序

先生成普通根盘文件，按目标机实际 userdata 的尺寸完成文件系统布局，保持内部日志、4 KiB 块和 YLP-ROOTFS 卷标。**文件系统 UUID、块数应从最终根盘副本读回，不能从另一台机器复制或者在生成后随意 resize。** 最终根盘需要：

- 完整实际 stage2 闭包（不能只放 `init` 链接），正常的 /etc/NIXOS、系统配置和账户。
- 由本次实际安装生成 `/nix/var/nix/profiles/system` → `system-1-link`，该链接指向初始实际 toplevel；`ylp-phase1-daily-square` → `ylp-phase1-daily-square-1-link`，后者指向配对的日用 toplevel。保持两个已封存锚点不动。可选后续代选择器不是首次安装必须项。
- [fs18](../stage1/fs18) 的根盘身份、用户态摘要、boot/EFI 自动挂载屏蔽、配置路径和完整 symlink 语义必须匹配；核验这些是为了避免误挂载，而不是取消门槛。
- 机主自己的 private registry、无线身份等输入保存在本地 root-only 目录。完整目标路径见对应服务源码；不复制维护者凭据或设备标识。

按 [stage1 完整输入](../stage1/README.md) 生成本次 `layout.sha256`、`etc/userdata.sha256`、`etc/userdata.range`、`etc/ylp-blocks`、`etc/ylp-fs-uuid`、`etc/ylp-g1`、`etc/ylp-system`、`etc/ylp-root.sha256` 和适配的 cmdline，全部来自自己的最终 GPT 记录、根盘和真实闭包。用同次 Image、notes、DTS、模块、固件和 listener 构建 initramfs，四文件封装校验。所有操作首先针对离线文件；核对回读、容量、摘要、文件系统状态；不可仅凭文件名判断。

### 5.1 把各阶段输出汇合到第一阶段

建一个私有构建记录，先固定以下路径（均为自己刚生成的文件夹）。各子指南中的 WORK 是各自任务的工作目录：NixOS 与 Linux 内核必须使用两个独立目录，下表的 WORK 专指日用内核工作区；ROOT 指 NixOS 指南的 personalized 输出目录。

| 变量/目录 | 来自哪一步 | 取什么 |
| --- | --- | --- |
| STOCK | [原厂提取](../reproduce/stock/README.md) | `seed/firmware/` → 日用工作区 `$WORK/seed/firmware/`；完整 72 项 `stage1/ylp/firmware/` → `$LOCAL/ylp/firmware/` |
| BOARD | [板级源码](../reproduce/board-inputs/README.md) | exact base.dtb → `BASE_DTB`；完整 23 项通过 SHA 的 PCM40 输入 → `$WORK/seed/pcm/` |
| PAIR | [本机 GPT 配对](../reproduce/loader/README.zh-CN.md) | `layout.sha256` 放 `$LOCAL/`；`etc/userdata.sha256` 与 `etc/userdata.range` 放 `$LOCAL/etc/`；另存 `selection.bin` 供 BM01 |
| ROOT | [已个性化 NixOS 根盘](../nixos/reproducible/README.md) | `rootfs.ext4` 是目标 userdata 产物；并将本地的 `ylp-system`、`ylp-g1`、`ylp-fs-uuid`、`ylp-blocks`、`ylp-root.sha256` 五件放 `$LOCAL/etc/` |
| WORK | [日用内核构建](local-build.md) | `daily-obj/arch/arm64/boot/Image`、`daily-obj/notes.bin`、`board.dtb`、`modules/early/` 中完整早期模块（37）; 其余树内模块从同次 Kbuild 暂存 |

根盘最终分配的磁盘空间由用户决定。离线根盘可小于 userdata 分区容量，默认 reserve 只增加额外 1 GiB，而不自动使用整盘；若想使用接近完整容量，应在生成最终 UUID、块数及 stage1 配对前完成扩容（不得超过实测分区范围）。不要在封装 recovery 后再改变根盘大小。不要传输维护者的数百 GB 根盘。

依据实际记录生成单行 cmdline（以下是 v0.1.2 布局模板，尖括号必须替换成本机实际值，文件末尾一个 LF）：

```text
rdinit=/fs18 root=PARTUUID=<本机userdata-PARTUUID> iommu.strict=1 iommu.passthrough=0 ylp.kernel=<同次Kbuild-release> ylp.mode=rw ylp.generation=unified1 firmware_class.path=/run/ylp/firmware init=<根盘实际ylp-system>/init panic=0 console=tty0
```

将其放 `$LOCAL/cmdline` 和四文件输出目录，同时取同次 Image 与 notes。以 [stage1/inputs.list](../stage1/inputs.list) 为最终清单：还须构建 busybox/dropbear、四件运行库与 sensor listener，渲染 Pogo 服务模板并加入本机的 early SSH 公钥。按[stage1 构建说明](../stage1/README.md)完成所有文件，先核对嵌套清单再生成 initramfs。在 [日用构建](local-build.md) 的最后阶段将 `Image, board.dtb, initramfs.cpio.gz, cmdline` 及 SHA 清单封入 `recovery_a.ext4`。

树内模块共 66 个，按[模块树暂存入口](../tools/netfs-modules.sh)把同次 66 项生成到独立目录，记录目录 SHA-256、`notes.bin` 与依赖索引。晚期按需加载之前核验其 notes 与运行内核完全相同，使用对应目录的模块，而不是复制其他内核的 `/lib/modules`；详见 [local-build](local-build.md)。

## 6. 首装：产物、分区与执行顺序

此处指已经解锁且具备自定义系统启动条件的目标机，不包含解锁、修改验证或 GPT 迁移方案。Use at your own risk。备份原数据和原厂分区，确认独立的恢复路线，核对实际标签和容量。Linux A/B 与原厂槽是不同概念。

| 检查点 | 本地构建产物 | 将它部署到哪个分区 | 先决条件 |
| --- | --- | --- | --- |
| ① Loader | 完整经授权的 Android v4 BM01 96 MiB 载荷 | `boot_a` | ELF + 控制 FDT + 目标机配对 + 受支持的外层封装；不是裸 ELF 或未完成的中间 payload |
| ② 独立恢复 | 独立完整 Android v4 RAM 救援 96 MiB | `boot_b` | 必须不依赖 userdata；B2 仍未独立实机验收，确保另有已知有效的恢复途径 |
| ③ Root | 最终 `rootfs.ext4` / 用户自己生成的 NixOS 文件系统 | `userdata` | 本次闭包、权限、登录、目标机本地身份、实际尺寸，数据会丢失；不是别人的 userdata |
| ④ Daily Linux | 配对的 `recovery_a.ext4`，64 MiB，四文件 | `recovery_a` | 根盘最终 UUID/块数、实际系统代、对应 Linux Image/DTB/initramfs/cmdline 已验证 |
| ⑤ Spare Linux | 配对的备用 64 MiB 卷（可选） | `recovery_b` | A 首次启动稳定并有回退方案后再准备；不要求首次安装就覆写 B |

**实施顺序**：先完整构建并核验上述 ①–④ 的离线产物（③ 的最终文件系统与闭包必须早于 ④ 的封装）。然后在已验证的设备维护环境中核对分区标签、范围和实际容量，逐件部署至表中分区；先确保可恢复，根盘和主用卷正确配对后才启动。使用目标设备支持的正常部署接口；每次对照已授权目标、大小和摘要，独立核对写入结果。不要改 GPT、ABL、EFISP、Gunyah 或其他分区，不把 Android 固件槽当作 BM01 Linux 卷选择。

若原厂引导失败或固件 A 成功状态不满足第一阶段要求，依据原厂支持的恢复机制完成合法的启动准备；构建工具不会更改校验或伪造成功标记。首次启动先验证 BM01、四文件 Linux 卷、切根及实际登录，再验证驱动。若关键前提不具备，报告阻塞而非重复写入其他分区。

### 启动故障分层

下面从失败发生的阶段反查组件。设备实际写入须有所有者授权并核对回读；仓库不提供通用自动安装或解锁工具。见[分区说明](boot-layout.zh-CN.md)。

| 现象 | 首先排查什么 |
| --- | --- |
| 仍停在原厂引导、`Error verifying vbmeta image: OK_NOT_SIGNED` 或 `vbmate verify fail`、计数减少或槽不可启动 | 原厂引导前提、当前固件槽状态和官方恢复路径；说明失败发生在 Linux/NixOS 之前。不要盲目重制根盘或修改/伪造校验与成功标记 |
| BM01 不显示、菜单版本 unknown | 最初阶段检查 boot_a 的完整封装和控制树（ELF 不是 boot.img）；菜单已显示而 version unknown 仅代表可选 manifest 缺失/格式不符 |
| 菜单显示但不能加载 Linux | 所选 recovery 的容量、4 KiB 无日志 ext4、四件载荷、边界检查、真实目标 GUID 及对应选择记录；区分 A/B 内核卷和固件槽 |
| Linux 进入 RAM，出现 YLP_RAM、`wrong-bootargs`、`wrong-release`、`slot-readonly` | 看 [stage1/fs18](../stage1/fs18) 的原始停止理由：本机 GPT、notes/命令行、现有固件成功状态均需逐项核对，不跳过 |
| YLP_WAIT userdata、no-root、uuid、block-count、wrong-root-or-policy | 系统尚未切根。检查目标机自己的 userdata、最终 ext4 身份、真实闭包、锚点、挂载屏蔽、摘要与 selector，保留原始日志 |
| 成功切根但黑屏/无桌面、无网络、无声 | 查系统代、显示管理器、实际已载模块、DTB/固件和对应板级服务；单独区分硬件驱动、用户态 DNS/桌面与服务配置 |

记录每个组件状态“可构建、离线验证、同板已实测、当前目标机未验证、缺输入”，并保存脱敏错误日志。先定位失败层级再修复，避免刷错其他分区或反复重建无关产物。

## 7. 后续维护与验收

已安装用户可沿[平板原生构建](tablet-build.zh-CN.md)复用增量缓存，仅改变有需要的内核/模块和 listener，NixOS 用户态与内核卷保持独立。保留 A 或 B 中已验证的备用卷、已用系统代和 GC roots；不要随普通 NixOS 升级改写 sealed anchor 或执行无差别代际 GC；若更换根盘或其身份，先重新生成配对数据。

首装或内核更新验收须区分：正常冷启、桌面/登录、165 Hz、触控、Pogo、音频保护、音视频、Wi-Fi/BT、USB、传感器、正常睡眠唤醒；DP、10 Gbps USB、救援 B2 等按 [hardware.md](hardware.md) 的实际范围标记未验。只阅读上传的回执不算自己上板通过。不要为验收引入日用常驻监测脚本。默认只提交源码、配置、摘要、可复现步骤和脱敏结果，不提交固件、镜像、个人数据及私钥。

## 8. 复刻完成的标准与仍缺的工作

最终应有独立目标设备的合法输入清单、固定源码、完整可重复的 BM01/救援/内核/第一阶段/NixOS 构建、目标机配对、普通文件离线读回、独立恢复方案和实际设备验收。当前公开版**尚未达到仅从公开源码＋原厂合法输入就可独立构建全功能日用**的一致性标准：已补充可复现的基础/控制 DTB、离线 ARMd 中间载荷、原厂 W00 提取与 NVM 生成、部分 PCM40 源码及本机自定义 NixOS 构建；最终授权引导封装、独立救援、每机保护校准配对及全功能日用服务仍以相应参考入口的真实状态为准，第二台设备需要独立验收。不要掩盖这些缺口；逐项报告实际缺失文件、来源、格式、所需版本和阻塞阶段。
