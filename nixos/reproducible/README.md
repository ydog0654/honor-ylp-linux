# Reproducible ARM64 NixOS stage 2 / 可自定义 ARM64 NixOS 根系统

[Agent guide](../../docs/agent-guide.md) · [中文完整手册](../../docs/reproduce-from-zero.zh-CN.md) · [Stage 1 pairing](../../stage1/README.md)

This is the source build entry for a configurable stage 2, not an installer.
It does not flash anything, modify GPT, create boot images, acquire firmware,
or change any boot verification setting. It also does not distribute a usable
tablet's userdata, passwords, Wi-Fi identity or sensor calibration. Do all work
on ordinary files on a build host, using your own board's lawful inputs.
The v0.1.2 Nixpkgs pin is taken from the checkout's [shell.nix](../../shell.nix).
Physical use assumes the owner has already prepared/unlocked their own
target and verified a recovery path. It is at the owner's own risk; this
source entry cannot unlock a device or make unverified hardware safe.

这是可定制第二阶段的公开构建入口，不是首装工具。只从源码生成普通文件，不刷写、
改分区表或改启动校验机制，不带任何设备私有输入或镜像。使用当前源码固定的 Nixpkgs；
原厂数据以目标设备自己的合法备份和对应验证记录为准。

## 1. Profile / 选择配置

Start outside the Git checkout, in an owner-only directory (mode 0700).
Use an actual ASCII checkout path and a host with ARM64 build capability.
On x86-64, configure a trusted ARM64 builder before running these commands.

```sh
umask 077
mkdir -m 700 "$HOME/ylp-stage2"
export WORK="$HOME/ylp-stage2"
export REPO=/absolute/ascii/path/to/honor-ylp-linux
# Use profile.daily.example.json for the hardware daily integration.
# Use profile.example.json for a starter system when local inputs are missing.
cp "$REPO/nixos/reproducible/profile.daily.example.json" "$WORK/profile.json"
# Edit the private profile JSON before building.
```

| Setting / 选项 | Meaning / 含义 |
|---|---|
| `username` | Owner-chosen local account, ordinary UID 1000; no root or reserved names / 自选普通用户名 |
| `hostname` | Hostname, independent of fixed system.name used by fs18 / 可自选主机名 |
| `timezone`, `locale` | IANA timezone and zh_CN.UTF-8 or en_US.UTF-8 / 时区与语言 |
| `profile` | `gnome` (password required; GNOME/Wayland) or `minimal` (no desktop) / 桌面或最小命令行 |
| `network` | `dhcp` (GNOME uses NetworkManager) or `offline`; USB management remains distinct / 网络策略 |
| `components` | Optional daily (matched full hardware service configuration; GNOME only), browser (Firefox), media (MPV and PipeWire), development (GCC, make), droidloom (Android tools only) / 可选组件 |
| `packages` | Extra package attribute strings from the pinned nixpkgs, e.g. `"vim"`, `"mpv"`; duplicates rejected; ARM64 availability still matters / 额外 Nixpkgs 软件 |
| `password` | Boolean; **not** the actual password; `true` requires owner prompt during finalization / 仅选择是否设置密码 |
| `ssh_key` | Null or the owner's Ed25519 public key, no comment/private key; password SSH and root SSH are disabled / 仅用户自己公钥，可选 |

A key-only minimal profile (`password: false`, with public key) cannot use local
password login or password-based sudo. Do not select it for a local GNOME login.
Actual plaintext and password hashes **must not be serialized into this JSON,
Git, command arguments, Nix store, or build logs**. The SSH public key is not a
secret; nevertheless the per-owner profile should stay private.

最小系统可选仅公钥，不支持本地密码登录或密码 sudo；GNOME 必须选择设置密码。
密码和密码哈希不得写进 JSON、Git、命令行、Nix Store 或构建日志。

## 2. Build only ordinary files / 构建源码产物

```sh
cd "$WORK"
nix-build "$REPO/nixos/reproducible/default.nix" \
  --argstr configPath "$WORK/profile.json" -A toplevel -o system
nix-build "$REPO/nixos/reproducible/default.nix" \
  --argstr configPath "$WORK/profile.json" -A rootfs -o image
nix-store -qR "$(readlink -f system)" > closure.txt
```

`system` points to the actual ARM64 NixOS system closure; `image` points to the
unpersonalized ext4 file. This build embeds the chosen editable configuration
under /etc/nixos and the allowlisted public board modules. It creates the initial
`system-1-link` and `ylp-phase1-daily-square-1-link` generation anchors and the
boot/EFI automount masks expected by current public fs18. The image label is
YLP-ROOTFS. It deliberately does not embed any password hash or device-local
sensor/radio data; do not boot it as a password profile before personalization.
The initial closure registration is handled by `ylp-register.service`.

这一步仅为普通文件：ARM64 系统闭包与未个性化的 ext4 文件。生成已配对锚点和
boot/EFI 自动挂载屏蔽，保留用户可编辑的系统配置；密码和设备私有数据另建。
修改选定配置或软件后必须重新核对系统闭包，不能沿用其他构建的路径。

## 3. Local private personalization / 离线个性化与根盘配对

Use the **verified target userdata partition capacity in bytes**, not an
example value or another device's capacity. An owner enters a password at the
host terminal only. The finalizer validates the base image, copies it into
a new output directory under an owner-only parent, optionally enlarges the
ordinary file, and inserts the hash outside of any Nix build. No block device
is accepted. It verifies ext4 geometry, clean filesystem, labels, installed
generation links, masks, actual ARM64 systemd and root-owned init, and only
then creates the private output. The target-specific ext4 UUID and block count
are read from the finalized copy, not copied from any other device.

```sh
# Set USERDATA_BYTES to the verified partition capacity from the target.
python3 "$REPO/nixos/reproducible/finalize.py" \
  "$(readlink -f "$WORK/image")" "$WORK/personalized" \
  --userdata-bytes "$USERDATA_BYTES" --reserve-mib 1024
```

This prompts securely for a password only if requested by the profile.
The root file receives the password hash in root-owned
`/var/lib/ylp/user-password.hash` with mode 0600; the unpersonalized source
file and derivation remain untouched.

If the owner already has a validated sensor snapshot and/or wireless identity
record from the **same physical target**, add optional arguments:

```text
--sensor-snapshot /private/path/board.bin --sensor-sha256 <independently recorded digest>
--radio-record /private/path/ylp-macbt.bin --radio-sha256 <independently recorded digest>
```

The inputs must be ordinary mode 0400/0600 files owned by the builder, with
matching independent hashes. Snapshot format and names are checked against
[stage1/pd/service.c](../../stage1/pd/service.c); MACBT envelope and public key
fingerprint are checked offline. The driver still checks CID/signature when
loaded on the own device; the offline reader cannot authorize another device's
record. No script in this directory derives an identity, exports it or changes
firmware. See [firmware map](../../docs/firmware.md) and
[complete system guide](../../docs/reproduce-from-zero.md) for source paths.
If no matching record exists, wireless initialization is not enabled by an
unverified substitute. The matching radio record is required for onboard Wi-Fi.
The daily profile requires a verified sensor snapshot; daily+DHCP also
requires the matching MACBT record. Finalization refuses to label a missing
device record as ready. The stage1 PCM40 module/protection material and
board firmware are independently required.

机主密码在受信任的终端输入，不进 Nix；脚本只修改自己创建的私有普通文件副本，
不能传入真实分区。传感器和无线身份文件必须来自同一目标设备并通过独立校验。
缺少设备专属输入就保留对应功能未就绪，不借用其他设备的数据。

The final output consists of a private `rootfs.ext4` plus five root pairing files:

- `ylp-system`, `ylp-g1`: actual initial system store path
- `ylp-blocks`, `ylp-fs-uuid`: final ext4 block count and filesystem UUID
- `ylp-root.sha256`: hash and relative path of the actual init

Use these five files in the [stage 1 input recipe](../../stage1/README.md) along
with the **separately derived device GPT/userdata records**, actual matching
kernel/notes, effective command line, firmware and module manifests. This
script neither creates the target GPT records nor changes the partition
layout. Do not resize the finalized root afterward without regenerating its
pairing files. Keep the two installed generation anchors and retain their
closures during later updates.

最终私有输出的五个配对文件直接从制成的普通 ext4 文件读取。配合目标机真实 GPT
信息及同批内核/notes、cmdline、固件与模块提交到第一阶段构建。后续改变文件系统
UUID、块数或根系统路径时须重新核对，不删除仍被引用的两份初始系统代/GC root。

## 4. Hardware integration boundaries / 硬件服务边界

The starter profile reuses the public hardware, display/CABL, NCM/USB,
touch, sensor readiness and radio services, including the Pogo Esc
correction. It enables generic PipeWire with the `media` component and
leaves suspend disabled. No desktop automount of Android/rescue
filesystems is allowed. The source-generated firmware mount masks and
controller-matched UFS read-only rules protect non-userdata partitions;
the whole UFS disk is never switched read-only. There are no personal
SSH keys or private network defaults.

The optional `daily` component combines the repository's published media,
audio protection client and sleep policy on GNOME:

| Service or component | Integration and missing inputs |
|---|---|
| Sensor, Pogo, cover, radio | Stage1 handoff plus local checksum and signed board record; require the same-device sensor snapshot; require MACBT when network=dhcp. Retain board-specific service gates |
| Display & CABL | Public desktop modules; GNOME brightness and CABL retain panel-device gates |
| Microphones & DP audio | Generated UCM route table (AMIC3/AMIC1/AMIC5, MM3, 48 kHz), published three-channel voice filter and conditional DP topology. The board's matching topology/firmware remains mandatory. The pinned 1.6.11 PipeWire source uses the published ALSA patch, checked with zero fuzz |
| Six speakers | Published volume and tone filters; sole PCM40 loader supplied by stage1 /run/slot192/20-slot192.conf, with digest and release checks. The speaker owner arms only after capture readiness and successful protected PCM40 module checks, and removes the arm before stopping. No arbitrary amplifier register writes or fallback protection values |
| Camera | Existing public libcamera/SoftISP and GNOME camera package, with public tuning/IPA and SPA recipes; target-specific board tree plus matching camera firmware remain required |
| Sleep | Existing public desktop/sleep.nix and sleep.py. A request still requires locked actual UID-1000 Wayland seat, blank display, quiet capture, armed/nonfailed PCM40, wakeup-count and kernel result validation. Without matching board resources, the guard rejects; it does not fake successful suspend |
| Iris and Droidloom | Patched player/browser recipes are separately pinned to FFmpeg 9.1 and the desktop Nixpkgs documented in [Iris recipes](../media/iris/); this stage2 input is pinned to its original system revision with FFmpeg 9.0.2. Keep the independent player paths, and test actual decode. Droidloom build tools/patches are source-only, not Android images |

The UCM routing and NixOS service composition are project-authored
integration code; no private protected PCM40 tuning, factory calibration,
or original firmware blob is included. The full daily protected output
must have the matching licensed/owner-local PCM40 base and board inputs
described by the other repository components. Missing stage1 material is
not repaired by adding a software package. Do not claim complete daily
acceptance until real hardware tests cover all selected features. DP is
still subject to its separate hardware acceptance boundary.

普通 GNOME/minimal 模式只启用已知基础服务，默认不挂起。`daily` 模式组合原项目
已公开的 UCM 路由、三麦处理、PCM40 保护客户、音效、相机和睡眠协调；仍要配对
目标机的本地记录、原厂固件、拓扑、板级树与 PCM40 保护输入。PCM40 由 stage1
负责唯一装载路径，仅在已验证无故障的保护驱动中 arm；睡眠脚本必须真正确认锁屏、
黑屏、音频静止、PCM40 保护状态及内核回执。缺少输入就拒绝，不使用猜测参数。
Iris 的 FFmpeg 9.1 另有固定 Nixpkgs 版本且独立构建，当前系统入口保持 7.4
原 rootfs 的固定版本；Droidloom 默认不含安卓镜像。DP 外接实际功能仍须单验。

### Windows/macOS and manual offline variant (optional finalizer)

Windows and macOS developers may inspect firmware backups using
ordinary-file tools and use WSL2 (on Windows), a Linux VM or a trusted ARM64
Linux builder for Nix and e2fsprogs. NixOS is not built by native Windows or
Darwin-only utilities. The Python
finalizer is a convenience, not a mandatory installer. Without it:

1. Resolve the Nix output's actual ordinary file; verify the expected
   ext4 magic/label, 4 KiB blocks and internal journal with `dumpe2fs -h`.
   Copy it into an empty private workspace. Do not point any offline tool
   at `/dev/sd*`, a mounted filesystem or a Windows physical drive.
2. If additional space is needed, check the target userdata capacity,
   enlarge only the ordinary copy, run e2fsck and resize2fs there. Record
   its *final* filesystem UUID and block count using dumpe2fs.
3. Generate the owner's hash at a local terminal (`openssl passwd -6`
   prompts interactively); keep it in a new owner-only file outside the
   checkout. On the offline root copy import it into
   `/var/lib/ylp/user-password.hash`, root:root 0600, with parent
   root:root 0700. For a key-only minimal profile leave the local
   password locked. For daily import the previously verified sensor record
   as /var/lib/ylp-private/board.bin and, if network=dhcp, the verified
   MACBT file as /var/lib/ylp-private/ylp-macbt.bin. That directory is
   root:root 0700; both ordinary files are root:root 0600. Use debugfs
   on the regular file or an authorized, isolated image-only Linux
   mount; inspect ownership and compare readback bytes. Do not send hashes
   or board records through Nix or shared logs.
4. Read the actual profile links with `debugfs -R 'stat ...' rootfs.ext4`.
   Both `nix/var/nix/profiles/system-1-link` and the
   `ylp-phase1-daily-square-1-link` must resolve to the same installed
   ARM64 system closure. Verify the six boot mount masks and the generator
   mask below /usr/local/lib/systemd; all must link to /dev/null.
   Hash the root-owned executable <toplevel>/init from the root copy.
5. Create the five pairing files listed above with newline-terminated
   contents: full system store path (twice), decimal filesystem blocks,
   final filesystem UUID, and `SHA256  nix/store/.../init` (no leading slash).
   Run `e2fsck -fn` and verify the whole ordinary output before handing
   these files to the separate stage1 recipe.

Windows/macOS 端可以做普通文件的固件取证，NixOS/ARM64 编译请在 Windows WSL2、Linux VM 或
可信 ARM64 builder 上进行。Python 个性化脚本可选；手工先复制 Nix 生成的
普通 ext4 文件，再按上述顺序校验容量、最终 UUID/块数、导入机主密码哈希和经过
核验的同机记录、检查系统代与挂载屏蔽、填写五件 stage1 配对文件并只读回检。
绝不能把离线文件处理命令当作物理分区刷写工具。

## 5. Verification and maintenance / 验收与维护

Run `nix-instantiate --readonly-mode` with the same arguments for each
`-A toplevel` and `-A rootfs` before committing a variant. Evaluate and
build without device writes. Verify the complete actual stage1→stage2
handoff and a first login using the selected non-maintainer account before
claiming installation readiness; a generic ARM64 VM can check user login
and desktop, not the tablet's actual hardware. Verify the real hardware
separately. Retain the owner config under /etc/nixos, fixed source pin,
closure and stage1 record, but never upload the personalized image or
private inputs.

Offline checks only establish buildability/format/pairing; they cannot
prove a first installation on a new device. This entry contains no
real-device write/install/update automation.

先对实际选择的 NixOS 配置和普通根盘求值、构建、回读，再独立确认用户登录和
stage1→stage2 启动。通用 ARM64 虚拟机只用于用户态验证；真机功能和首次安装
均需独立验收。保留用户自己的配置文件与闭包，不上传私有镜像、设备记录和口令。

### Development self-check / 开发自查

```sh
cd "$REPO/nixos/reproducible"
python3 -B -m unittest -v test_finalize
```

The tests exercise real e2fsprogs on synthetic ext4 files and verify immutable
source bytes, owner-only output, root anchor and UUID/block identity, password
material isolation, capacity rejection and rejection of non-regular or linked
input. The GNOME, password-minimal, key-only-minimal and GNOME daily variants
were evaluated with the pinned nixpkgs for both system and rootfs
derivations; a GNOME profile without a password was rejected. The public
optional-DP ALSA patch also passed a zero-fuzz dry run against the pinned
PipeWire 1.6.11 source. This is an evaluation and
offline image preparation check, **not** a new hardware installation result.

本入口已核对四种配置的两个 Nix derivation 求值和普通文件自查。没有重新构建
大型 NixOS 闭包、刷机或宣称第二台设备实机验收。
