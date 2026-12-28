# Reproduce YLP-W00 Linux / NixOS from zero: agent implementation guide

[中文](reproduce-from-zero.zh-CN.md) · [Agent guide](agent-guide.md) · [Full-system inputs](full-build.md) · [Stock file map](firmware.md)

**Prerequisite: an already-unlocked HONOR MagicPad 3 Pro YLP-W00 VB / SM8850P ready for authorized custom-system boot. Use at your own risk. Migration erases original userdata; preserve backups and an independent recovery route.**

 These recipes are included in the v0.1.3 source release; the earlier v0.1.2 reproduction snapshot remains available at `89802242df41e2aaa5b2c988a2ac42abc3e91fec`. The older v0.1.2 tag does not contain reproduce/ or nixos/reproducible/. This guide is for the device owner and their authorized coding agent. It describes the entire architecture, available public build entry points, the location and provenance of local inputs, and the remaining reproducibility gaps. **It is not an installer or a validated first-install procedure for arbitrary new units.** Migration replaces the original Android userdata; the owner must back up their data and establish an independent recovery route first.

## 0. Host platforms and checkpoints

Read the [reproduction workflow index](../reproduce/README.md) for exact
inputs, output formats and reference implementations. Use your own tools
where possible; the scripts are optional offline source references. Do not
commit firmware or generated images.

- Windows: supported archive extraction (e.g. 7-Zip) and PowerShell
  `Get-FileHash -Algorithm SHA256` work locally. Use WSL2, a Linux VM or
  remote Linux host for EROFS, dynamic partition decoding, DTB, Linux,
  U-Boot, NixOS and ext4 build steps.
- macOS: available archive tools and `shasum -a 256` check ordinary
  inputs. Android platform-tools support device connections where
  supported by the device. Use a Linux VM or remote host for building
  and ext4 handling. Apple Silicon can use an ARM64 Linux VM; Intel
  Macs need an ARM64 builder or configured emulation.
- Linux: prefer the pinned Nix toolchain; compatible extraction and
  readback tools are fine if results match. x86-64 needs ARM64 build
  capability for NixOS.

Prepare a clean, ASCII-path checkout and pin the source snapshot:

```sh
git clone https://github.com/ydog0654/honor-ylp-linux.git
cd honor-ylp-linux
git switch --detach v0.1.3
git rev-parse HEAD
test -d reproduce/stock && test -d nixos/reproducible
```

The validated GPT pairing recipe expects the six-LU geometry of the 512 GB variant. Other capacities need independent geometry checks; do not change GPT to make the fixed layout pass.

Do not deploy until the matching checkpoint outputs and recovery route
are verified. A mismatch calls for source/format/board investigation, not
changing security state or making up missing values.

## 1. Establish the target and owner choices

| Item | Source of information |
| --- | --- |
| Model, board revision, storage capacity, MagicOS version | Device information, stock OS settings, the owner's firmware and device tree compatibility data; verify YLP-W00 VB and compatibility with the 11.0.0.117 SP4 inputs |
| Current boot mode, firmware slot, unlock and custom-system boot readiness | Owner's official device status and read-only bootloader information; these are prerequisites, not checks to bypass |
| Partition identities and geometry | Owner's actual primary/backup GPT records for all six UFS LUs, partition labels, ranges, PARTUUIDs, logical/physical sector sizes and capacities |
| Backups | Owner's original boot/recovery and GPT records, stock filesystem backups, board identity/calibration, and any personal data to retain; checksum and retain an independent recovery route |
| Build version | Fixed project tag/full commit, Linux and U-Boot upstream pins, pinned Nixpkgs; see [source revisions](sources.md) |
| System choices | Username, hostname, locale, time zone, GNOME or minimal, DHCP or offline network, optional software and the owner's SSH public key. A separate owner Ed25519 public key is mandatory for the stage1 transient diagnostic NCM SSH even when stage2 SSH is disabled. The owner enters passwords locally; never disclose them to the agent or store them in Git/Nix Store |
| Resources | ARM64 native builder or suitable ARM64 build environment with sufficient storage; serialize large builds and VMs when memory is limited |

On a Linux-running target, `lsblk -o NAME,SIZE,LOG-SEC,PHY-SEC,PARTLABEL,PARTUUID,FSTYPE,LABEL,UUID,MOUNTPOINTS`, `findmnt /`, `uname -r`, and the actual `/sys/kernel/notes` can form part of the read-only inventory. Device node numbers depend on the device and environment. Never reuse the maintainer's /dev/sdX names, UUIDs, disk capacities, MACs, credentials or per-device calibration.

## 2. Obtain the local firmware and board inputs

Start with a legally obtained matching stock package or that device's own backup. Preserve originals read-only; record the original and extracted files' SHA-256. Determine the container and filesystem with `file`. Sparse and dynamic partition containers may need to be unpacked to ordinary logical filesystem images first, including the target slot's vendor filesystem. Only use normal extraction tools on already lawfully accessible inputs; do not attempt to bypass encryption or authentication.

The reviewed SP4 backup used `images/modem_a.img`, `images/bluetooth_a.img`, and `logical/slot-a/vendor_a.img`; use the actual backup inventory rather than assuming those filenames. For EROFS modem/vendor images, use erofs-utils' `dump.erofs` to extract individual files. For a Bluetooth image that 7-Zip recognizes, list the archive before extracting its actual paths. Examples operate on ordinary offline files:

```sh
file "$MODEM_IMAGE" "$VENDOR_IMAGE" "$BLUETOOTH_IMAGE"
# Use only after confirming the input is EROFS:
dump.erofs --cat --path=/image/peach/amss20.bin "$MODEM_IMAGE" > "$PRIVATE/amss20.bin"
dump.erofs --cat --path=/firmware/vpu40_2v.mbn "$VENDOR_IMAGE" > "$PRIVATE/vpu40_2v.mbn"
7z l "$BLUETOOTH_IMAGE"
```

| Stock location (relative to partition root) | What to find | Destination or role |
| --- | --- | --- |
| vendor `/firmware/` | gen80200_aqe.fw, gen80200_gmu.bin, gen80200_sqe.fw, gen80200_zap.mbn, vpu40_2v.mbn | Place under seed/firmware using the [five-file manifest](../kernel/daily-firmware.sha256); embedded in Image |
| modem `/image/peach/` | amss20.bin, aux_ucode20.elf, phy_ucode20.elf, qdss_trace_config_v2.cfg, regdb.bin, ylp_w10_bdwlan.elf | initramfs `ylp/firmware/ath12k/WCN7861/hw2.0/` |
| modem `/image/` | tmel_peach_20.elf; ADSP `adsp.mdt` and segments, `adsp_dtb.mdt` and segments | qca/ and qcom/kaanapali/ylp/ respectively; see the exact segment list in [firmware map](firmware.md) |
| bluetooth `/image/` | brhbtfw20, brhperifw20 and brhperinv20 files | qca/; stock brhbtnv20.b34 is not the adjusted W00 NVM; renaming it does not work |
| vendor `/lib64/libafehalT174BJ3200.so` | two touch firmware ranges in the verified SP4 HAL | ilitek/; [specific byte offsets and sizes](firmware.md#touch--触摸) apply only to that verified version |
| vendor `/etc/sensors/`; target device persist `/sensors/registry/` (runtime `/mnt/vendor/persist/sensors/registry/`); device tree `/proc/device-tree/honor_sensor_info/product_name` | sensor configs, registry and product name from the owner's device | private Sensors PD `YLPSPD3` registry snapshot; format defined in [listener source](../stage1/pd/service.c); root-local data, never publish |
| Stock DTB/DTS and runtime FDT | board compatible strings, wiring, GPIO, supplies, clocks and resources | Reference evidence only, not replacements for the [adapted Linux DTS](../board/), integrated Linux base DTB or U-Boot control FDT |
| Lawful public inputs | wireless-regdb data/signature pair and the two project-built audio topologies | Follow [firmware map](firmware.md); keep paired regulatory inputs together |

The W00 NVM need not be supplied by the maintainer: use Bluetooth's
`/image/brhbtnv20.b34` and `/image/hn_bt_rf_ylp_w00` (14,049 B and 6,195 B for this
verified SP4 release). Apply the 234 original tag/offset/value records and
check the final digest. [Stock preparation](../reproduce/stock/README.md)
documents all input hashes, formats, source paths and optional reference tools.
This was reproduced from the actual SP4 stock image. The same guide describes
the owner's original `images/oeminfo.img` and vendor
`/lib64/libfacsignedapi_share.so` for the 813-byte device-bound MACBT record,
and the Sensors PD file-container format. Preserve the original signature and
CID verification; never reuse another unit's data or fabricate a signature.

[stage1/inputs.list](../stage1/inputs.list) lists exact initramfs paths; [full-system inputs](full-build.md) describes the remaining local inputs. For each file record stock version, source partition/path, size, original and extracted hashes, runtime relative path, rights and intended feature. If hashes differ, check firmware revision, extraction format and offsets; never fill a gap with another board's files.

**Additional non-firmware inputs:** [reconstructed integrated Linux base DTB and PCM40](../reproduce/board-inputs/README.md) (the historical base DTB is byte-identically rebuildable, and some protection/calibration data must be derived locally), [BM01 control DTB and target selection record](../reproduce/loader/README.md), adjusted W00 radio NVM, independent lawful board radio identity, Sensors PD snapshot, and full daily hardware service configuration. PCM40 cannot be reconstructed by renaming a stock shared library; never guess protection coefficients. Report the affected stage/feature if an input cannot be obtained. The firmware map covers the verified SP4 paths, not guaranteed independent acquisition of every extra input.

## 3. Build the four separate layers

| Layer | Artifact | Entry and requirements |
| --- | --- | --- |
| Loader | boot_a, 96 MiB Android v4 image, ARMd + U-Boot BM01 | [U-Boot guide](../u-boot/README.md) creates an ELF; [control FDT, target record and ARMd intermediate payload](../reproduce/loader/README.md) are now source-buildable; authorized final carrier still required |
| Independent rescue | boot_b, 96 MiB Android v4 image with RAM root | Must not depend on userdata. B2 rescue boot has not been hardware accepted; see [independent RAM diagnostic and historical B2 boundary](../reproduce/loader/README.md). Do not rely on it as the sole recovery path |
| Linux | recovery_a and optional recovery_b, each 64 MiB raw ext4 without journal | [Daily build](local-build.md) prepares matched Image, board.dtb, initramfs.cpio.gz and cmdline; [volume packer](../tools/volume.py) creates/checks ordinary files |
| Root | userdata, raw ext4 with internal journal, 4 KiB blocks, label YLP-ROOTFS, target-specific capacity | Build the owner's own NixOS closure, accounts, desktop, packages and local board data; pair its system generations with the Linux volume |

Linux A/B in BM01 selects **kernel volumes**, not Android firmware active slots. Same-board manual Linux B and return to A have been tested. Keep factory ABL/EFISP/Gunyah and GPT unchanged. Do not change these components, partition tables or security checks to make a candidate fit. No need to transfer someone else's hundreds of gigabytes of userdata: build a new root for the owner's unit and pair its identity. Missing independent recovery, firmware boot prerequisites, complete carrier, or matching board identity are deployment blockers.

## 4. Build an owner-selected NixOS

### 4.1 Collect choices

| Choice | Guidance |
| --- | --- |
| Login/hostname | Owner selects them, e.g. tabletuser/tablet. Normal UID 1000 and wheel/video/audio groups. **system.name remains ylp-w00** for the stage1 selector's allowed system path; network hostname can differ |
| Password | Owner enters it locally for graphical login. Never use default/empty passwords or write plaintext in Nix. Use a root-only local hash file or trusted offline account initialization; do not put hashes in Git, the Nix Store or release artifacts |
| Desktop | GNOME is the daily-tested direction; minimal is suitable for development. Other desktops need separate display/power integration validation |
| Language and time zone | Choose zh_CN.UTF-8 or en_US.UTF-8, an IANA zone, fonts and optional input methods |
| Networking | DHCP/NetworkManager or offline; use this unit's radio identity. Preserve early NCM and do not treat the USB gadget as ordinary WLAN |
| SSH | Optional own public key; never reuse maintainer keys, passwords or addresses. Prefer key login and disallow root/password SSH login; private keys stay with the owner |
| Software | Choose browser, mpv/FFmpeg, editor, dev tools, input methods, etc. Media hardware decode, six speakers, three microphones and Droidloom need separate matching hardware integration; installing packages alone does not enable them |

### 4.2 Build the ARM64 userspace and offline root

**Prefer the [customizable NixOS root build entry](../nixos/reproducible/README.md)** for daily setup: choose profile.daily.example.json for GNOME, or profile.example.json for the starter/minimal profile. This provides a reference implementation: owner selects the username, hostname,
locale, time zone, GNOME/minimal, network, packages and optional public key,
then independently provisions credentials and target-specific data outside
the Nix Store. The following Nix examples explain the minimal userspace/manual path only; they are not an equivalent substitute for the daily configuration. The
agent may use its own compatible tooling.

The public `nixos/default.nix` is the minimal headless example, not a complete daily desktop. Verify it using the [build guide](build.md). Store owner configuration outside the checkout and use the selected release's Nixpkgs pin in `shell.nix`. ARM64 builds natively; an x86-64 host needs a suitable trusted ARM64 builder or preconfigured emulation. The following is a customizable userspace starting point, not a full daily service configuration. Copy this release’s public nixos/ source into board/ beside the owner configuration; replace the sample values. The configuration must never contain credentials or password hashes.

```nix
# owner-config.nix (example, not the public locked appliance profile)
{ lib, pkgs, ... }:
{
  imports = [
    ./board/hardware/ylp-w00.nix
    ./board/desktop/brightness.nix
  ];
  system.name = "ylp-w00";
  system.stateVersion = "26.11";
  boot.kexec.enable = false;
  fileSystems."/" = {
    device = "/dev/disk/by-label/YLP-ROOTFS";
    fsType = "ext4";
    noCheck = true;
  };
  networking.hostName = "tablet";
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
  services.openssh.enable = false; # separately configure user's own key if wanted
  # Do not suspend without the complete daily protection/sleep services.
  systemd.sleep.settings.Sleep.AllowSuspend = false;
  systemd.sleep.settings.Sleep.AllowHibernation = false;
  environment.systemPackages = with pkgs; [ firefox mpv git vim ];
}
```

For minimal remove GNOME/GDM/brightness imports and desktop dependencies; for offline disable NetworkManager and DHCP. If enabling SSH, supply the owner's **public key** and merge the following options into the same module, replacing the sample username and key:

```nix
users.users.tabletuser.openssh.authorizedKeys.keys = [ "<owner's own Ed25519 public key>" ];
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

The owner generates a local password hash at a trusted terminal, for example `umask 077; openssl passwd -6 > "$PRIVATE/user-password.hash"` (PRIVATE is an existing owner-only directory). This prompts for a password; never pass it in the command line, print the hash or share this file. Provision it into the offline root with the permissions described below. Evaluate the chosen options and confirm package availability on aarch64. Save this separate local expression as `build-root.nix`; owner is the absolute path of owner-config.nix:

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
# $REPO and $OWNER_CONFIG are real ASCII absolute Nix path arguments.
# Once, if board/ does not yet exist beside the owner configuration:
# cp -R "$REPO/nixos" "$(dirname "$OWNER_CONFIG")/board"
nix-build build-root.nix --arg repo "$REPO" --arg owner "$OWNER_CONFIG" -A toplevel --no-out-link
nix-build build-root.nix --arg repo "$REPO" --arg owner "$OWNER_CONFIG" -A rootfs --no-out-link
```

Record the actual toplevel and its `nix-store -qR` closure plus image digest. A software/config change may change the store path; re-pair accordingly. For a new offline ordinary root image file, the owner enters the password locally, generates a hash, and initializes the root-local `/var/lib/ylp/user-password.hash`; root:root 0700 parent and 0600 file. Do not pass the hash to a Nix expression, environment.etc text, derivation or public log. A key-only minimal option uses a locked local password and user's own public key; it is not a password-authenticating GNOME setup. Provision the account and permissions outside the Nix build on the owner's own offline root. Then independently test that the selected non-maintainer login and chosen desktop work in an ARM64 QEMU or authorized test environment. Generic QEMU is not hardware validation; pair the root and stage1 as below.

### 4.3 Integrate the daily hardware services

Add and separately verify the full hardware integration using [integration](integration.md), [media components](../nixos/media/) and [hardware evidence](hardware.md):

- Stage1's `/run/ylp` handoff, matching module/notes manifest, NCM/shared serial, touch/Pogo, QSH/ADSP and on-demand services. [Readiness modules](../nixos/readiness/) are components, and radio.nix needs the matching board startup script; do not invent it.
- CABL, GNOME brightness adapter, ALSA UCM, PipeWire and speaker protection, three microphones/cameras, IIO. Independent media binaries do not establish full daily service operation; keep PCM40 protection and matching tuning intact.
- Use [Iris recipes](../nixos/media/iris/) and verify actual decode/DMA-BUF. [Droidloom](../nixos/media/droidloom/README.md) uses matching package/patch versions and does not include an Android rootfs by default.
- Pair all 37 early and 66 late modules and the userspace with the same build. Without the daily protection and confirmed sleep services, keep automatic suspend disabled; a minimal login is not daily acceptance.

The commands are a customizable offline userspace/root starting point. Full daily replication still requires the unpublished build components and local inputs documented in [full-system inputs](full-build.md). Mark it partially complete until they are supplied and tested.

## 5. Pair the root and package the Linux boot volume

Build the root as an ordinary file first; prepare its filesystem layout for the actual userdata extent. Preserve internal journal, 4 KiB blocks and YLP-ROOTFS. **Read the UUID and block count from the final root file**, not another device or a pre-resize image. The final root needs:

- Actual complete stage2 closure, not just an init symlink; normal /etc/NIXOS, own configuration and login.
- Real installed profile links: `/nix/var/nix/profiles/system` → `system-1-link` → initial actual toplevel and `ylp-phase1-daily-square` → `ylp-phase1-daily-square-1-link` → the paired daily toplevel. Retain these sealed anchors. The later optional stage2 selector is not a first-install requirement.
- Root identity, init digest, boot/EFI automount masks, path and link semantics required by [fs18](../stage1/fs18); meet these conditions, do not disable the checks.
- Owner-only private registry and radio inputs according to actual service paths; never clone another unit's identity or credentials.

Follow [stage1 recipe](../stage1/README.md) to derive `layout.sha256`, `etc/userdata.sha256`, `etc/userdata.range`, `etc/ylp-blocks`, `etc/ylp-fs-uuid`, `etc/ylp-g1`, `etc/ylp-system`, `etc/ylp-root.sha256` and matching cmdline from the target's actual GPT records, final root and closure. Build initramfs with the same Image, notes, DTB, modules, firmware and listener; pack and validate all four files. Operate on ordinary offline files first. Check readback, sizes, hashes and filesystem state; filenames alone do not identify a deployable artifact.

### 5.1 Join the stage outputs

Create a private build record and use actual directories just generated. Subguides use WORK as a task-local variable: keep NixOS and kernel workspaces separate. WORK below means the daily kernel workspace; ROOT means the personalized output directory in the NixOS guide.

| Directory variable | Source | Copy into target staging |
| --- | --- | --- |
| STOCK | [Local stock extraction](../reproduce/stock/README.md) | seed/firmware/ → $WORK/seed/firmware/; complete 72 stage1/ylp/firmware/ files → $LOCAL/ylp/firmware/ |
| BOARD | [Board source](../reproduce/board-inputs/README.md) | Exact base.dtb → BASE_DTB; 23 verified PCM40 source/inputs → $WORK/seed/pcm/ |
| PAIR | [Target GPT pairing](../reproduce/loader/README.md) | layout.sha256 → $LOCAL/; etc/userdata.sha256 and etc/userdata.range → $LOCAL/etc/; selection.bin is a separate BM01 input |
| ROOT | [Personalized root](../nixos/reproducible/README.md) | rootfs.ext4 for userdata; copy the five local ylp-system, ylp-g1, ylp-fs-uuid, ylp-blocks and ylp-root.sha256 files to $LOCAL/etc/ |
| WORK | [Daily Linux](local-build.md) | daily-obj/arch/arm64/boot/Image, daily-obj/notes.bin, board.dtb, and modules/early/ with 37 early modules; retain other same-build in-tree modules |

The owner decides how much userdata capacity to allocate; the default reserve
adds 1 GiB, not the entire partition. Enlarge the ordinary root file to the
desired size within the measured target extent before finalizing the root
UUID/block count and stage1 pairing. Do not resize after packaging recovery.
Do not transfer the maintainer's root.

Create the following exact single-line v0.1.2 cmdline template, replacing all
angle-bracket placeholders with the actual local values; one final LF:

```text
rdinit=/fs18 root=PARTUUID=<actual-userdata-PARTUUID> iommu.strict=1 iommu.passthrough=0 ylp.kernel=<same-build-kernel-release> ylp.mode=rw ylp.generation=unified1 firmware_class.path=/run/ylp/firmware init=<actual-ylp-system-toplevel>/init panic=0 console=tty0
```

Use it in $LOCAL/cmdline and the four-file output; use the same Image and
notes. The [exact stage1 input list](../stage1/inputs.list) also requires
busybox/dropbear, four runtime libraries, the matching sensor listener,
rendered Pogo service templates and the owner's early SSH public key.
Follow [stage1 recipe](../stage1/README.md) and verify nested manifests
before building initramfs. Follow [daily volume assembly](local-build.md)
to package the four matching files as recovery_a.ext4.

The same build has 66 in-tree modules. Stage their independent indexed tree
with [netfs-modules.sh](../tools/netfs-modules.sh), retain its manifest and
notes.bin, and require the notes to match the booted kernel before an on-demand
late module load. Never substitute another kernel's /lib/modules.

## 6. First install: exact artifact mapping and order

For an already-unlocked target ready for authorized custom boot. Use at your
own risk; keep the original data backups and an independent recovery route.
Check real labels, geometry and supported device interface rather than
copying another unit's block device names.

| Checkpoint | Local artifact | Deploy to | Prerequisite |
| --- | --- | --- | --- |
| 1. Loader | Complete authorized 96 MiB Android v4 BM01 carrier | `boot_a` | ELF, control FDT, device-local record and supported outer carrier; not an ELF or intermediate payload |
| 2. Independent recovery | Complete independent 96 MiB Android v4 RAM rescue | `boot_b` | Must not depend on userdata; B2 not independently hardware accepted; retain another proven recovery route |
| 3. Root | Owner's finalized `rootfs.ext4` / NixOS filesystem | `userdata` | Real closure, login, root identity and size; erases previous data; never clone a stranger's userdata |
| 4. Daily Linux | Matched four-file 64 MiB `recovery_a.ext4` | `recovery_a` | Final root UUID/block count, actual system generation, matching Image/DTB/initramfs/cmdline |
| 5. Spare Linux | Optional matching 64 MiB spare volume | `recovery_b` | Prepare separately after stable A and rollback; not mandatory for first install |

Build and check all four required layer artifacts as ordinary files first.
The finalized root in step 3 precedes packaging step 4. In a verified
device maintenance environment, check each actual partition label,
range and capacity; deploy one at a time to the indicated partition,
using the supported device interface. Confirm each authorized target,
size, digest and readback; preserve recovery, then boot the matching
root and primary volume. Do not change GPT, ABL, EFISP, Gunyah or other
partitions. Android firmware active slot and BM01 Linux A/B are separate.

If original boot prerequisites or existing firmware A success state fail,
use the supported official recovery procedure, not a changed verification
check or forged success record. First boot verifies BM01, actual Linux
payload, root switch and login, then the hardware. If necessary prerequisites
are missing, stop at the named layer rather than rewrite unrelated partitions.

### Layered diagnosis

Diagnose according to the stage that actually failed; physical deployment needs owner authorization and readback. No generic unlocking or security modification tool is provided. See [partition layout](boot-layout.md).

| Symptom | First diagnostic layer |
| --- | --- |
| Stock bootloader, `Error verifying vbmeta image: OK_NOT_SIGNED` / `vbmate verify fail`, retry decrease or unbootable slot | Original firmware boot prerequisites, current firmware slot status, documented official recovery. This is before U-Boot/Linux; don't rebuild NixOS or forge/change verification or successful-slot records |
| BM01 absent or version unknown | If absent, check complete boot_a carrier and control tree (ELF is not boot.img). If menu works but version unknown, optional manifest is missing or malformed |
| Menu appears but selected Linux fails to load | Check recovery capacity, 4 KiB clean ext4 without journal, four payloads, target GUID/selection record and bounds; distinguish A/B kernel volumes from firmware slots |
| Linux in RAM; YLP_RAM, wrong-bootargs, wrong-release, slot-readonly | Read [fs18](../stage1/fs18) stop reason; check target GPT, actual notes and cmdline, existing successful firmware slot |
| YLP_WAIT userdata / no-root / uuid / block-count / wrong-root-or-policy | Before root switch: target's own root device, final filesystem identity, actual closure and anchors, mount masks, digest and selector |
| Root switch OK, but black screen/no desktop/network/sound | Running generation, display manager, actually loaded modules, DTB/firmware and hardware services; distinguish driver from desktop and network configuration |

For each component state built, offline validated, same-board tested, target-unverified or missing inputs; preserve redacted logs. Fix the failing layer rather than repeatedly rebuild unrelated components.

## 7. Daily maintenance and target acceptance

For installed devices use [native tablet builds](tablet-build.md) and retain incremental caches. Keep Linux volumes and the NixOS userspace separate; update matched modules/listener as needed. Retain a proven A/B rollback volume, referenced generations and GC roots. Do not rewrite sealed anchors during ordinary NixOS updates or indiscriminately collect generations. Re-pair if root identity changes.

Accept on the actual device: cold boot, normal login, 165 Hz, touch/Pogo, speaker protection/audio/video, Wi-Fi/BT, USB, sensors and normal suspend/resume. DP, USB 10 Gbps and B2 rescue remain limited by [hardware evidence](hardware.md). Reading an older receipt is not physical acceptance of a new unit. Do not add persistent diagnostic scripts to the daily system. Public contributions should be source, configuration, manifests and redacted results, not proprietary binaries, images, personal data or credentials.

## 8. Reproduction completion and remaining work

A complete reproduction must include lawful target-specific inputs, fixed source, repeatable BM01/rescue/kernel/stage1/NixOS builds, pairing and offline readback, independent recovery, and physical target acceptance. **v0.1.3 is not yet a fully independent all-features daily build from public source plus lawfully acquired stock firmware alone.** The exact base/control DTBs, pre-signing ARMd payload, stock files/W00 NVM preparation, part of PCM40 and customizable NixOS now have source entries. The authorized final carrier, independent rescue, per-device protection input compatibility and complete daily service verification remain bounded by the respective reference manuals. A new unit needs separate acceptance. Report missing file, provenance, expected format/version and affected stage rather than substituting an unverified artifact.
