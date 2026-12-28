#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Build BM01 pre-signing payloads from verified ordinary files only.

This tool never connects to a device, operates on a block device, changes
security settings, or creates verification metadata. Its output is not a
flashable/signed boot image.
"""
import argparse
from hashlib import sha256
import os
from pathlib import Path
import re
import stat
import struct
import subprocess
import tempfile
from uuid import UUID
from zlib import crc32

ELF_SHA = "4188bd4d4c8bf78eb62a6b3da54342b5fda5aac5fd7768c6c49a54d9ea9597be"
CONTROL_SHA = "73e334e1a4bac68b90044e064a41f1900158e8fd971e88eb90d7fa21c64c3ff8"
COPY_SHA = "6628b1f783ea32a8b8f9a9a0fde83c291fc6944f804783a9e1d23c9ef20f214f"
BLOCK = 4096
ENTRY = 128
ARM_SIZE = 2 << 20
CMDLINE = "ylp.entry=181cg"
GEOMETRY = [(124483584, 124483072, 3), (4096, 4091, 1), (4096, 4091, 1),
            (8192, 8187, 1), (425984, 425979, 4), (24576, 24571, 1)]
TARGETS = {"userdata": (0, 64, None), "boot_a": (4, 26, 24576),
           "recovery_a": (4, 40, 16384), "recovery_b": (4, 81, 16384),
           "boot_b": (4, 67, 24576)}


def need(cond, msg):
    if not cond:
        raise ValueError(msg)


def digest(buf):
    return sha256(buf).hexdigest()


def read(path, limit, exact=None):
    """Do not follow symlinks, read devices, or accept oversized inputs."""
    path = path.absolute()
    need(path.resolve() == path, "use a direct ordinary input path")
    with os.fdopen(os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), "rb") as f:
        meta = os.fstat(f.fileno())
        need(stat.S_ISREG(meta.st_mode) and 0 < meta.st_size <= limit
             and (exact is None or meta.st_size == exact), "input type or size")
        data = f.read(limit + 1)
        need(len(data) == meta.st_size, "input changed while reading")
    return data


def new_dir(path):
    path = path.absolute()
    need(path.resolve() == path and not any(
        (p / ".git").exists() for p in (path, *path.parents)), "private output outside Git required")
    need(not os.path.lexists(path), "output already exists")
    path.mkdir(mode=0o700)
    return path


def write_new(path, data):
    with path.open("xb") as f:
        os.fchmod(f.fileno(), 0o600)
        f.write(data)
    need(read(path, len(data), len(data)) == data, "output readback mismatch")


def primary(path, geometry):
    blocks, back, pages = geometry
    size = (2 + pages) * BLOCK
    raw = read(path, size, size)
    head, array = raw[BLOCK:BLOCK + 92], raw[2 * BLOCK:]
    need(head[:8] == b"EFI PART" and
         struct.unpack_from("<II", head, 8) == (0x10000, 92) and
         head[20:24] == bytes(4) and
         struct.unpack_from("<4Q", head, 24) == (1, blocks-1, 6, back-1) and
         struct.unpack_from("<QII", head, 72) == (2, len(array)//ENTRY, ENTRY),
         "GPT header geometry mismatch")
    need(crc32(head[:16] + bytes(4) + head[20:]) ==
         int.from_bytes(head[16:20], "little") and
         crc32(array) == int.from_bytes(head[88:92], "little"), "GPT CRC mismatch")
    return head[56:72], array


def layout(records):
    """Same immutable layout binding as stage1; not current slot verification."""
    layouts, disks, seen, targets = [], set(), set(), {}
    for lu, geom in enumerate(GEOMETRY):
        disk, array = primary(records / f"lun{lu}-primary.bin", geom)
        need(any(disk) and disk not in disks, "invalid or repeated disk GUID")
        disks.add(disk)
        h = sha256(disk)
        spans = []
        for pos in range(0, len(array), ENTRY):
            entry = array[pos:pos+ENTRY]
            h.update(entry[16:48] + entry[56:])
            if not any(entry[:16]):
                continue
            guid = entry[16:32]
            need(any(guid) and guid not in seen, "invalid or repeated partition GUID")
            seen.add(guid)
            first, last = struct.unpack_from("<QQ", entry, 32)
            need(6 <= first <= last < geom[1], "invalid partition range")
            spans.append((first, last))
            name = entry[56:].decode("utf-16le").split("\0", 1)[0]
            if name in TARGETS:
                lun, index, length = TARGETS[name]
                need(name not in targets and (lu, pos//ENTRY) == (lun, index) and
                     entry[56:] == name.encode("utf-16le").ljust(72, b"\0") and
                     (length is None or last-first+1 == length), "unexpected target layout")
                targets[name] = (guid, first, last-first+1)
        spans.sort()
        need(all(a[1] < b[0] for a, b in zip(spans, spans[1:])), "overlapping GPT entries")
        layouts.append(h.hexdigest())
    need(targets.keys() == TARGETS.keys(), "missing expected YLP partitions")
    guid, first, length = targets["userdata"]
    partuuid = str(UUID(bytes_le=guid))
    selection = b"".join(targets[name][0] for name in ("recovery_a", "recovery_b", "boot_b"))
    fields = {
        "layout.sha256": "\n".join(layouts),
        "userdata.partuuid": partuuid,
        "etc/userdata.sha256": digest(partuuid.encode()),
        "etc/userdata.range": f"{first*8} {length*8}",
        "bm01.sha256": digest(selection),
    }
    return fields, b"YLPBM001" + bytes(4) + selection + bytes(4)


def derive(records, out):
    fields, record = layout(records)
    out = new_dir(out)
    (out / "etc").mkdir(mode=0o700)
    for name, value in fields.items():
        write_new(out / name, (value + "\n").encode())
    write_new(out / "selection.bin", record)
    print("Six primary GPT records verified; generated private pairing inputs.")


def relocate(elf, work):
    raw = read(elf, 16 << 20)
    if digest(raw) != ELF_SHA:
        # Normalize a verified ordinary-file copy, not an arbitrary device.
        source = work / "source.elf"
        write_new(source, raw)
        out = work / "normalized.elf"
        subprocess.run(["llvm-objcopy", "--strip-debug", source, out], check=True)
        raw = read(out, 16 << 20)
    need(digest(raw) == ELF_SHA, "BM01 normalized ELF digest mismatch")
    # Existing pinned BM01 AArch64 copy, no arbitrary relocated binary supported.
    segment = raw[BLOCK:BLOCK + 0x8e5e0]
    image = bytearray(segment[:0x7a228])
    load = 0xc7800000 + BLOCK
    for pos, kind, addend in struct.iter_unpack("<QQq", segment[len(image):]):
        need(kind == 1027 and pos % 8 == 0 and pos + 8 <= len(image)
             and 0 <= addend < 901200, "unexpected BM01 RELATIVE relocation")
        struct.pack_into("<Q", image, pos, load + addend)
    need(digest(image) == COPY_SHA, "relocated runtime digest mismatch")
    return image


def assemble(code, tree, record):
    need(len(record) == 64 and record[:12] == b"YLPBM001" + bytes(4)
         and record[-4:] == bytes(4), "expected matching selection, default A")
    need(digest(code) == COPY_SHA, "runtime copy mismatch")
    need(len(tree) == 115784 and digest(tree) == CONTROL_SHA, "control DTB mismatch")
    armd = bytearray(ARM_SIZE)
    struct.pack_into("<II6Q4sI", armd, 0, 0x14000000 | (BLOCK // 4), 0,
                     0, ARM_SIZE, 10, 0, 0, 0, b"ARMd", 0)
    armd[256:320] = record
    armd[BLOCK:BLOCK + len(code)] = code
    armd[0x100000:0x100000 + len(tree)] = tree
    return bytes(armd)


def package(records, stage, elf, control, out):
    fields, record = layout(records)
    # Every root and BM01 binding must refer to this same target layout.
    for name, value in fields.items():
        expected = (value + "\n").encode()
        need(read(stage / name, len(expected), len(expected)) == expected,
             "stage1 layout mismatch")
    need(read(stage / "selection.bin", 64, 64) == record, "selection record mismatch")
    tree = read(control, 115784, 115784)
    need(digest(tree) == CONTROL_SHA, "control DTB mismatch")
    with tempfile.TemporaryDirectory() as tmp:
        armd = assemble(relocate(elf, Path(tmp)), tree, record)
    # Produce the standard Android v4 header and padded ARMd payload only.
    # The authorized signing/packaging chain is independent.
    header = struct.pack("<8s9I", b"ANDROID!", ARM_SIZE, 0, 0, 1584, 0, 0, 0, 0, 4)
    payload = (header + CMDLINE.encode("ascii")).ljust(BLOCK, b"\0") + armd
    out = new_dir(out)
    write_new(out / "ARMd", armd)
    write_new(out / "android-v4.payload", payload)
    files = {"ARMd": armd, "android-v4.payload": payload}
    sums = "".join(f"{digest(data)}  {name}\n" for name, data in files.items())
    write_new(out / "SHA256SUMS", sums.encode())
    print("BM01 intermediate payloads verified; NOT a deployable boot image.")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest="mode", required=True)
    derive_parser = sub.add_parser("layout", help="derive private layout from offline GPT records")
    for name in ("records", "out"):
        derive_parser.add_argument(name, type=Path)
    package_parser = sub.add_parser("payload", help="assemble an ordinary pre-signing payload")
    for name in ("records", "stage", "elf", "control", "out"):
        package_parser.add_argument(name, type=Path)
    args = vars(p.parse_args())
    mode = args.pop("mode")
    os.umask(0o077)
    try:
        (derive if mode == "layout" else package)(**args)
    except (ValueError, OSError, UnicodeError, subprocess.CalledProcessError) as e:
        p.exit(1, f"Build stopped: {e}\n")


if __name__ == "__main__":
    main()
