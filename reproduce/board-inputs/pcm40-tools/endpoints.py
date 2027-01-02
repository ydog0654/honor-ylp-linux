# SPDX-License-Identifier: GPL-2.0-only
"""Bind the VA port payloads. This file has no DSP transport."""
if not __debug__:
    raise RuntimeError('assertions required')
from collections import defaultdict
from hashlib import sha256
from pathlib import Path
from struct import pack, unpack
import re
import sys

if not __debug__:
    raise SystemExit(2)
from acdb import Graphs

d, acdb = map(Path, sys.argv[1:])
def pinned(path, digest):
    b = path.read_bytes()
    assert sha256(b).hexdigest() == digest
    return b

g = Graphs(pinned(acdb,'17e85b5dd18596361b78ead234a995b8ce1be2548397c4c6b9be7252210843c1'))

# Same pinned ACDB and verified Audio11 LE field layout.
layout = '<IIHHIHHHHHH'
def table(name):
    return (g.words(name,4+i*12,3) for i in range(g.word(name,0)))

# Original numerical subgraph and module identity, no remapping by board role.
for label, key, value, tag, miid, width in (
    ('SINK',0xa2000000,0xa2000001,0xc0000004,0x4023,32),
    ('SOURCE',0xa3000000,0xa3000009,0xc0000005,0x4aa5,16)):
    sg = int(g.lookup(key, value)['subgraph'],16)
    desc, = [off for s,t,off in table('TMLU') if (s,t)==(sg,tag)]
    module = 0x0700100e if label == 'SINK' else 0x0700100f
    assert g.words('TMDE',desc,3) == (1,module,miid) and g.instances[sg][miid]==module
    assert g.formats[miid]=={(48000,width,8,1)}
    lu, = [o for s,t,o in table('MTKT') if (s,t)==(sg,tag)]
    assert g.words('MTLU',lu,2)==(1,8)
    for i in range(8):
        ch,de,do = g.words('MTLU',lu+8+i*12,3)
        assert ch==i+1 and g.words('MTDE',de,3)==(1,miid,0x0800101b)
        count,off = g.words('MTDO',do,2)
        assert count==1 and g.word('POOL',off)==28
        raw = g.tables['POOL'][off+4:off+32]
        assert unpack(layout,raw)==(3,0,1,1,255,8,32,0,0,0,0)
    # One parameter only, padded to 8 bytes. No media width override or graph command.
    param = pack('<4I',miid,0x0800101b,28,0)+raw+bytes(4)
    assert len(param)==48
    (d/(label.lower()+'.tdm')).write_bytes(param)
    print(label,hex(module),hex(miid),'VA_PRIMARY sync=internal oe=1 mask=ff slots=8x32 short_bit invert=0 delay=0')

maps = defaultdict(set)
pos = 0
while pos < len(g.tables['CDLU']):
    k,n = g.words('CDLU',pos,2)
    pos += 8
    for _ in range(n):
        de,do,_ = g.words('CDLU',pos+4*k,3)
        pos += 4*(k+3)
        if 0xffffffff in (de,do):
            continue
        for j in range(g.word('CDDE',de)):
            mid,pid = g.words('CDDE',de+4+j*8,2)
            if mid in (0x4023,0x4aa5):
                off = g.word('CDDO',do+4+j*4)
                maps[mid,pid].add(g.tables['POOL'][off+4:off+4+g.word('POOL',off)])
for m in (0x4023,0x4aa5):
    assert maps[m,0x0800113c]=={bytes(16)}
    print(hex(m),'CDLU parameters',sorted(hex(k) for mi,k in maps if mi==m))
    expected = {0x08001017,0x08001018,0x0800106a,0x0800113c}
    if m == 0x4aa5:
        expected.add(0x0800108a)
    assert {pid for mi,pid in maps if mi == m} == expected
    lane, = maps[m,0x0800106a]
    assert unpack('<HH', lane) == ((1 if m == 0x4023 else 2), 0)
    name = 'sink' if m == 0x4023 else 'source'
    (d/(name+'.lane')).write_bytes(pack('<4I',m,0x0800106a,4,0)+lane+bytes(4))
    assert maps[m,0x08001018] == {pack('<I',1)}
    print(name, "lane_mask", unpack("<HH", lane)[0], "frame_factor", 1)
assert maps[0x4aa5,0x0800108a]=={pack('<9H',8,*range(48,56))}
print('clock_config=zero src_channel_labels=48..55 physical_PA1_slot=UNKNOWN')
