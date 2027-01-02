#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Audio24 nominal model extraction, using only the locally generated tables."""
import re
import struct
import sys
from pathlib import Path
from topology import messages, get

if not __debug__:
    raise SystemExit("assertions required")
root = Path(sys.argv[1])
graph = (root / 'graph.inc').read_text()
expected = []
for key in ('g0', 'g1', 'g2'):
    sec = graph.split('u32 ' + key + '[] = {')[1].split('};')[0]
    words = [int(x, 16) for x in re.findall('0x[0-9a-f]+', sec)]
    records = messages(struct.pack('<1154I', *words[4:]))
    for side in (0, 1):
        value, = struct.unpack_from('<f', get(records, side, 0x2f, 60), 12)
        expected.append(int(value * 1000 + 0.5))
table = (root / 'banks.inc').read_text().split('set_re[] = {')[1].split('}')[0]
overrides = list(map(int, table.split(',')))
assert len(overrides) == 4 and min(expected) > 0
assert all(x > 0 and abs(x-y) < 1000 for x,y in zip(overrides, expected))
(root / 'nominal.h').write_text('static const u32 nominal24[] = {' +
                                 ','.join(map(str, expected)) + '};\n')
print("PASS Audio24 nominal model validation")
