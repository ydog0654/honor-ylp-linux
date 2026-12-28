#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Create an experimental disk-independent, read-only RAM diagnostic archive.

This is NOT the historical B2 board kernel, nor an installable boot image.
No real hardware operations; root contains no network server or maintenance
shell. A compatible rescue kernel still needs a verified board-DT handoff.
"""
import argparse
import gzip
from hashlib import sha256
from pathlib import Path
import os
import runpy
import stat
import struct
import subprocess

from bm01 import read, new_dir, write_new, need

HERE = Path(__file__).resolve().parent
INIT = b"""#!/bin/busybox sh
export PATH=/bin
/bin/busybox mount -t proc proc /proc
/bin/busybox mount -t sysfs sysfs /sys
/bin/busybox mount -t tmpfs tmpfs /run
echo 'YLP_RAM_DIAGNOSTIC_OFFLINE_CANDIDATE'
/bin/busybox uname -r
/bin/busybox cat /proc/mounts
/bin/busybox cat /proc/partitions
# No storage mount, replay, repair, user login, or network service.
while :; do /bin/busybox sleep 3600; done
"""


def verify_static(data):
    need(data[:6] == b"\x7fELF\x02\x01" and len(data) > 64, "expected ELF64 little-endian")
    kind, machine = struct.unpack_from("<HH", data, 16)
    need(kind in (2, 3) and machine == 183, "expected executable AArch64 ELF")
    offset = struct.unpack_from("<Q", data, 32)[0]
    size, count = struct.unpack_from("<HH", data, 54)
    need(size == 56 and 0 < count < 4096 and offset + count*size <= len(data), "ELF program header bounds")
    need(all(struct.unpack_from("<I", data, offset+i*size)[0] != 3
             for i in range(count)), "BusyBox needs a dynamic interpreter")


def build(busybox, out):
    data = read(busybox, 8 << 20)
    verify_static(data)
    subprocess.run(["sh", "-n"], input=INIT, check=True)
    encode = runpy.run_path(str(HERE.parents[1] / "stage1/build.py"))["encode"]
    entries = {}
    for name in ("bin", "dev", "etc", "proc", "sys", "run", "tmp"):
        entries[Path(name)] = (stat.S_IFDIR | 0o755, b"", (0, 0))
    entries[Path("bin/busybox")] = (stat.S_IFREG | 0o755, data, (0, 0))
    entries[Path("init")] = (stat.S_IFREG | 0o755, INIT, (0, 0))
    entries[Path("dev/console")] = (stat.S_IFCHR | 0o600, b"", (5, 1))
    payload = encode(entries)
    need(encode(entries) == payload and gzip.decompress(payload).startswith(b"070701"),
         "non-deterministic archive")
    out = new_dir(out)
    write_new(out / "ram-diagnostic.cpio.gz", payload)
    write_new(out / "SHA256SUMS", (sha256(payload).hexdigest() + "  ram-diagnostic.cpio.gz\n").encode())
    print("RAM diagnostic archive verified; board handoff and rescue kernel NOT verified.")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("busybox", type=Path)
    p.add_argument("out", type=Path)
    args = p.parse_args()
    os.umask(0o077)
    try:
        build(args.busybox, args.out)
    except (ValueError, OSError, subprocess.CalledProcessError) as e:
        p.exit(1, f"Build stopped: {e}\n")
