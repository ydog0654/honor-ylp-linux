# SPDX-License-Identifier: GPL-2.0-only
"""Keep channel identities separate from DSP ordinals. Export no tuning data."""
if not __debug__:
    raise RuntimeError('assertions required')
from pathlib import Path
from struct import unpack_from
import json
import subprocess
import sys


from acdb import Graphs


def selected(g):
    index = {}
    pos = 0
    while pos < len(g.tables['CDLU']):
        width, count = g.words('CDLU', pos, 2)
        pos += 8
        for _ in range(count):
            keys = g.words('CDLU', pos, width)
            de, do, _ = g.words('CDLU', pos+4*width, 3)
            pos += (width+3)*4
            if 0xffffffff in (de, do):
                continue
            for j in range(g.word('CDDE', de)):
                instance, param = g.words('CDDE', de+4+8*j, 2)
                if instance != 0x424a:
                    continue
                ptr = g.word('CDDO', do+4+4*j)
                size = g.word('POOL', ptr)
                data = g.tables['POOL'][ptr+4:ptr+4+size]
                assert len(data) == size and len(keys) == 1
                row = index.setdefault(keys[0], {})
                assert param not in row
                row[param] = data
    assert sorted(index) == list(range(0xf5000001, 0xf5000008))
    return index


def messages(data):
    assert len(data) == 4616
    size, n = unpack_from('<IH', data)
    pos = 8
    # The mixer repeats one command. Preserve order and multiplicity.
    stream = []
    for _ in range(n):
        proc, msg, length = unpack_from('<BBH', data, pos)
        pos += 4
        assert pos+length <= len(data)
        stream.append((proc, msg, data[pos:pos+length]))
        pos += length
    assert pos == size+8
    return stream


def get(stream, selector, command, length):
    (v,) = [v for s, m, v in stream if (selector, command) == (s, m)]
    assert len(v) == length
    return v
