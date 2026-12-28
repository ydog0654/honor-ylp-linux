# Local SP4 input preparation / 原厂输入本地准备

[Agent guide](../../docs/agent-guide.md) · [中文](../../docs/agent-guide.zh-CN.md) · [Firmware paths / 固件映射](../../docs/firmware.md)

**No stock binary, image, private calibration, device identity, password, or key
is included.** The tools work only on ordinary, lawfully accessible local
backup files or extracted filesystem trees and write new owner-local outputs.
No partition access, boot verification change, or write to a device is
implemented. Inputs and output files must remain outside this Git repository.

本目录只提供源码、提取程序和兼容摘要，不分发任何原厂文件。下述操作均针对用户
自己合法取得的离线镜像普通文件；保留原件及独立摘要，不在实机上操作分区。
源路径以实际备份为准，工具拒绝不匹配的 SP4 输入。不支持解密或修改启动验证。

## 1. Extract 72 stock-derived files / 提取 72 项原厂来源文件

**Manual-first:** using the full [source and target path map](../../docs/firmware.md),
individually extract the five vendor built-in firmware files, modem/Peach files,
Bluetooth files, ADSP image + segments and two validated HAL slices. For the
67 early stock-derived files use the relative destination names and checksums
in [sp4-early.sha256](sp4-early.sha256); for five Image inputs see
[daily-firmware.sha256](../../kernel/daily-firmware.sha256). Preserve file
bytes exactly. The complete 72-file early manifest includes five more
locally built or supplied files; don't copy an unrelated file into a missing
path. The Python extractor is optional, not a requirement. Windows/macOS
may use their normal verified extraction tools or the Linux builder.


The reviewed layout is `images/modem_a.img`, `images/bluetooth_a.img`,
and `logical/slot-a/vendor_a.img`. If the original package contains a dynamic
partition container, first unpack its vendor logical filesystem with the
appropriate normal offline tool. Verify the original backup against an
independent owner-held checksum manifest. Use `file` to identify formats. The
known modem/vendor images are EROFS; the known Bluetooth file can be read
using 7-Zip. An already extracted tree is also accepted.

```sh
nix-shell reproduce/stock/shell.nix
python3 reproduce/stock/extract.py --list

# Real absolute paths to YOUR local files or already extracted directories.
# All three must belong to the same matching stock release.
python3 reproduce/stock/extract.py \
  --modem "$BACKUP/images/modem_a.img" \
  --vendor "$BACKUP/logical/slot-a/vendor_a.img" \
  --bluetooth "$BACKUP/images/bluetooth_a.img" \
  --out "$PRIVATE/sp4-inputs"
(cd "$PRIVATE/sp4-inputs" && sha256sum --strict -c SHA256SUMS)
```

Choose a fresh output directory under an existing private parent. If a
path contains a symlink, use the actual absolute location. `--list` is
the exact reviewed mapping (source, target, SHA-256 and the touch HAL
ranges). Results:
- `seed/firmware/`: 5 files embedded by the daily kernel build.
- `stage1/ylp/firmware/`: 67 stock-derived files, including the two
  validated slices of the precise matching touch HAL.
- `source-map.json` and `SHA256SUMS`: local provenance; no values
  are read from a physical device. Five additional early inputs remain.

已用同板 SP4 的原始普通镜像和展开文件树分别复现，72 项逐件摘要均匹配。
触控 HAL 必须通过完整文件版本校验，不能对其他版本套用偏移。以下部分再补齐
stage1 所需 72 项；五个 Image 内建固件单独放 seed/firmware。

## 2. Factory W00 Bluetooth NVM / W00 原厂射频表

Source file: Bluetooth partition filesystem
`/image/brhbtnv20.b34` and `/image/hn_bt_rf_ylp_w00`. These are
the model-specific SP4 inputs. The original 234 RF adjustment records
are provided by the user's stock file, not this repository.
For a manual implementation, verify the original base and RF file hashes
as declared at the top of [bluetooth_nvm.py](bluetooth_nvm.py), parse the
type-2 NVM envelope and 106 little-endian tag-length records; traverse
the original three-line Tag/Offset/Value records in order, changing only
the exact byte at the declared tag's zero-based offset. Reject duplicated
targets and out-of-range offsets. The only four tag counts must be
35:5, 36:8, 87:160, 217:61; compare the complete final digest with
[early.sha256](early.sha256). No RF settings are invented or changed
beyond the original stock file. The optional reference script implements
these constraints.

```sh
umask 077
7z x -so "$BACKUP/images/bluetooth_a.img" image/brhbtnv20.b34 > "$PRIVATE/brhbtnv20.b34"
7z x -so "$BACKUP/images/bluetooth_a.img" image/hn_bt_rf_ylp_w00 > "$PRIVATE/hn_bt_rf_ylp_w00"
python3 reproduce/stock/bluetooth_nvm.py \
  --nvm "$PRIVATE/brhbtnv20.b34" --rf "$PRIVATE/hn_bt_rf_ylp_w00" \
  --out "$PRIVATE/sp4-inputs/stage1/ylp/firmware/qca/brhbtnv20-ylp-w00.b34"
```

Tested offline against actual SP4 files: 14,049 bytes, exact expected
SHA-256. This does **not** supply the owner's radio identity, nor replace
runtime board checks.

## 3. Other early files / 其他早期文件

Place the matching `regulatory.db` and `regulatory.db.p7s` from the
lawful wireless-regdb 2026.09.03 source into stage1/ylp/firmware.
Build the two AudioReach topology files via the pinned
[MM3/MM3+MM5 recipe](../../docs/build.md#joint-camera-and-audio-checks)
and place them according to [firmware map](../../docs/firmware.md):
`qcom/kaanapali/YLP-W00-Mic1-tplg.bin` and
`qcom/kaanapali/YLP-W00-Mic1-dp-tplg.bin`. Verify all 72 early files:

```sh
(cd "$PRIVATE/sp4-inputs/stage1/ylp/firmware" && sha256sum --strict -c "$REPO/reproduce/stock/early.sha256")
```

Do not use a hash check as a substitute for permission or a hardware test.
The early manifest contains only shared firmware/topology compatibility
hashes, not the owner MACBT record. The remainder of the daily build
still needs [local inputs](../../docs/full-build.md).

## 4. Owner's Sensors PD snapshot / 本机传感器快照

Obtain the same unit's own recorded trees from the matching, legally readable
stock vendor filesystem `/etc/sensors/` and persist filesystem
`/sensors/registry/` (runtime `/mnt/vendor/persist/sensors/registry/`).
Obtain the product_name file from the unit's own stock device-tree record,
runtime `/proc/device-tree/honor_sensor_info/product_name`. It must be
the original four-byte YLP string with NUL. Preserve the original file
modification times where available. No fabrication of missing calibration data.
For ordinary filesystem images, extract those directories using the normal
read-only filesystem tool appropriate to the format; maintain tree
structure. Use fresh private paths, not a maintainer snapshot.

```sh
python3 reproduce/stock/sensor_snapshot.py \
  --vendor-sensors "$PRIVATE/vendor/etc/sensors" \
  --persist-registry "$PRIVATE/persist/sensors/registry" \
  --product-name "$PRIVATE/product_name" \
  --out "$PRIVATE/board.bin"
```

Manual file format: the 8-byte YLPSPD3 magic (ASCII plus a terminating
NUL), little-endian uint32 entry count, then for each entry three LE uint32
fields (path byte count, content byte count, original mtime) followed by
ASCII absolute runtime path bytes and original content bytes. No padding
or trailing data. The selected trees must include the actual registry
index, config and config/json.lst and the owner's original product file.
Respect the reader's 512-entry/8 MiB limits and the per-entry length checks.
The snapshot matches the documented [YLPSPD3 reader](../../stage1/pd/service.c)
format. It requires the actual registry index and config list, enforces
limits and writes mode 0600. It does not authenticate/tune calibration or test
real firmware. A missing or invalid owner snapshot remains a blocker for
the associated service. Test used synthetic content, including missing/mismatched
product and existing-output rejections; no real snapshot is distributed.
Store snapshot and checksum in an owner-only directory and place the
file only at the location required by the selected NixOS sensor service.

## 5. Owner's signed MACBT / 本机原厂无线签名记录

The signed identity includes board/UFS-specific data and must be from the
**same physical unit**. OEMINFO is private. Never share its contents.
For the reviewed stock SP4 layout, the original is the owner's
`images/oeminfo.img` (96 MiB), while the matching public-key carrier
is the owner's vendor filesystem `/lib64/libfacsignedapi_share.so`.
Supply the OEMINFO digest from the owner's independent backup manifest,
not a newly computed digest as purported independent evidence:

```sh
umask 077
dump.erofs --cat --path=/lib64/libfacsignedapi_share.so "$BACKUP/logical/slot-a/vendor_a.img" > "$PRIVATE/libfacsignedapi_share.so"
python3 reproduce/stock/macbt.py \
  --oeminfo "$BACKUP/images/oeminfo.img" \
  --oeminfo-sha256 "$OWN_OEMINFO_BACKUP_SHA256" \
  --vendor-api "$PRIVATE/libfacsignedapi_share.so" \
  --out "$PRIVATE/radio-record"
```

Manual representation of the reviewed existing record: the input must
match the documented OEMINFO profile and signature-item layout in
[macbt.py](macbt.py), with the original 415-byte signed item intact and
the 398-byte pinned OEM DER public key taken from the matching original
vendor API. Concatenate those exact bytes; no signing operation occurs.
Validate the factory key fingerprint and record envelope as documented
in the reference and leave the original runtime verifier unchanged.
The local result is `ylp-macbt.bin` (813 bytes), mode 0600, and a private
checksum. The script recognizes only this independently verified OEM
record layout and public-key/signature envelope. It neither issues a
new signature nor reads a live device; **the original
[kernel identity provider](../../kernel/identity/macbt.c) still verifies
the actual unit's CID and OEM signature**. The same driver refuses another
unit's record. Do not modify the verifier or synthesize addresses.
Tested offline from the maintainer's authorized original stock backup
without printing any identity value; real target acceptance remains
necessary. Keep the user's output private. If this owner's valid
record is unavailable, keep the relevant radio function disabled.

## 6. Next stages / 后续构建

The generated folder is a partial private staging set, not firmware to
publish or a ready-made image. Follow the [full build and input inventory](../../docs/full-build.zh-CN.md)
and the linked reproducible board, root and loader recipes. Keep the
NixOS user profile, private data and actual artifacts out of Git.
