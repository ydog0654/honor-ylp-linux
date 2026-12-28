#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Restore the reviewed FDT string-table order without changing properties."""
from hashlib import sha256
from pathlib import Path
import struct
import sys

EXPECTED = "000d922076124a3be4154b477db95f01588e596eedcc6d535c186121ac9f33ce"

def repack(data, names):
    original = bytes(data)
    data = bytearray(original)
    magic, total, struct_off, str_off, rsv_off, version, last, boot, str_size, struct_size = struct.unpack_from(">10I", data)
    if magic != 0xd00dfeed or version != 17 or last != 16 or total != len(data) or not 40 <= rsv_off <= struct_off or struct_off + struct_size != str_off or str_off + str_size != total:
        raise ValueError("unexpected FDT layout")
    old = original[str_off:]
    entries = old[:-1].split(b"\0")
    if not old.endswith(b"\0") or any(not name or b"\0" in name for name in names) or len(names) != len(set(names)) or set(names) != set(entries):
        raise ValueError("unexpected property string names")
    new = b"\0".join(names) + b"\0"
    if len(new) != str_size:
        raise ValueError("unexpected string table size")
    # The original overlay/fdtput had two non-zero, ignored padding bytes.
    # Preserve these only at their historical named properties, not at an
    # arbitrary offset. This restores byte identity without changing a value.
    legacy_padding = {
        b"/soc@0/usb@a600000" + b":" + b"role-switch-default-mode": b"a",
        b"/pmic-glink/connector@0" + b":" + b"data-role": b"e\0\0",
    }
    path = []
    pos = struct_off
    while pos < str_off:
        token, = struct.unpack_from(">I", data, pos)
        pos += 4
        if token == 1:
            end = data.index(0, pos, str_off)
            path.append(bytes(data[pos:end]))
            pos = (end + 4) & ~3
        elif token == 3:
            length, offset = struct.unpack_from(">II", data, pos)
            if offset >= len(old):
                raise ValueError("invalid property name offset")
            name = old[offset:old.index(0, offset)] + b"\0"
            new_offset = new.find(name)
            if new_offset < 0:
                raise ValueError("missing property string")
            struct.pack_into(">I", data, pos + 4, new_offset)
            end = pos + 8 + length
            pos = (end + 3) & ~3
            key = b"/".join(path) + b":" + name[:-1]
            padding = legacy_padding.pop(key, None)
            if padding is not None:
                if len(padding) != pos - end or any(data[end:pos]):
                    raise ValueError("unexpected legacy padding")
                data[end:pos] = padding
        elif token == 2:
            path.pop()
        elif token == 9:
            if pos != str_off:
                raise ValueError("unexpected trailing structure")
            break
        elif token != 4:
            raise ValueError("unknown FDT structure token")
        if pos > str_off:
            raise ValueError("invalid FDT structure")
    if legacy_padding or path:
        raise ValueError("unexpected legacy padding or node path")
    data[str_off:] = new
    if sha256(data).hexdigest() != EXPECTED:
        raise ValueError("unexpected project daily-base DTB digest; refusing output")
    return bytes(data)

if __name__ == "__main__":
    inp, manifest, output = map(Path, sys.argv[1:])
    result = repack(inp.read_bytes(), manifest.read_bytes().splitlines())
    with output.open("xb") as f:
        f.write(result)
    print(EXPECTED, output)
