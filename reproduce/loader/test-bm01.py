#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Ordinary-file-only synthetic GPT + exact public payload tests."""
from hashlib import sha256
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from uuid import UUID
from zlib import crc32

import bm01

PARTS = {0: [(64, "userdata", 512, 4096)], 4: [
    (26, "boot_a", 256, 24576), (40, "recovery_a", 32768, 16384),
    (67, "boot_b", 65536, 24576), (81, "recovery_b", 98304, 16384)]}


def guid(index):
    return UUID(int=(index+1) << 96).bytes_le


def record(lu, parts=None):
    blocks, back, pages = bm01.GEOMETRY[lu]
    entries = bytearray(4096*pages)
    for index, name, start, length in PARTS.get(lu, []) if parts is None else parts:
        struct.pack_into("<16s16sQQQ72s", entries, index*128, b"GPT type", guid(index),
                         start, start+length-1, 0, name.encode("utf-16le"))
    header = bytearray(4096)
    struct.pack_into("<8sIIIIQQQQ16sQIII", header, 0, b"EFI PART", 65536, 92, 0, 0, 1,
                     blocks-1, 6, back-1, guid(lu), 2, 32*pages, 128, crc32(entries))
    struct.pack_into("<I", header, 16, crc32(header[:92]))
    return bytes(4096) + header + entries


class Test(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.records = self.root / "records"
        self.stage = self.root / "stage"
        self.records.mkdir()
        for lu in range(6):
            (self.records / f"lun{lu}-primary.bin").write_bytes(record(lu))

    def test_layout(self):
        bm01.derive(self.records, self.stage)
        selection = guid(40) + guid(81) + guid(67)
        self.assertEqual((self.stage / "selection.bin").read_bytes(),
                         b"YLPBM001" + bytes(4) + selection + bytes(4))
        self.assertEqual((self.stage / "bm01.sha256").read_text(), sha256(selection).hexdigest()+"\n")
        self.assertEqual((self.stage / "etc/userdata.range").read_text(), "4096 32768\n")
        with self.assertRaises(ValueError):
            bm01.derive(self.records, self.stage)

    def test_bad_records_no_output(self):
        path = self.records / "lun4-primary.bin"
        valid = record(4)
        cases = [valid[:-1], record(0), record(4, parts=PARTS[4][1:]),
                 record(4, parts=PARTS[4] + [(82, "other", 256, 1)]),
                 record(4, parts=PARTS[4][:-1] + [(81, "recovery_b", 98304, 512)])]
        for pos in (4096 + 56, 8192 + 52):
            cases.append(valid[:pos] + bytes([valid[pos] ^ 1]) + valid[pos+1:])
        for i, bad in enumerate(cases):
            path.write_bytes(bad)
            with self.subTest(i=i), self.assertRaises(ValueError):
                bm01.derive(self.records, self.stage)
            self.assertFalse(self.stage.exists())

    @unittest.skipUnless(len(sys.argv) == 3, "provide actual pinned U-Boot ELF and control DTB")
    def test_exact_payload(self):
        elf, tree = map(Path, sys.argv[1:3])
        bm01.derive(self.records, self.stage)
        out = self.root / "out"
        bm01.package(self.records, self.stage, elf, tree, out)
        data = (out / "ARMd").read_bytes()
        self.assertEqual(len(data), 2<<20)
        self.assertEqual(data[256:320], (self.stage / "selection.bin").read_bytes())
        self.assertEqual(data[56:60], b"ARMd")
        self.assertEqual(sha256(data[4096:4096+0x7a228]).hexdigest(), bm01.COPY_SHA)
        self.assertEqual(data[0x100000:0x100000+115784], tree.read_bytes())
        self.assertEqual((out / "android-v4.payload").read_bytes()[4096:], data)
        with self.assertRaises(ValueError):
            bm01.package(self.records, self.stage, elf, tree, out)
        (self.stage / "layout.sha256").write_text("0"*64+"\n")
        with self.assertRaises(ValueError):
            bm01.package(self.records, self.stage, elf, tree, self.root/"bad")
        self.assertFalse((self.root/"bad").exists())


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
