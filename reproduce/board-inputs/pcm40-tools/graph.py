# SPDX-License-Identifier: GPL-2.0-only
"""Join YLP stock PCM stream and speaker subgraphs without exporting tuning data."""
if not __debug__:
    raise RuntimeError('assertions required')
import hashlib
import json
from pathlib import Path
import sys
from xml.etree import ElementTree


from acdb import Graphs

stock = Path(sys.argv[1]).resolve()
for line in (Path(__file__).parent/'INPUTS.sha256').read_text().splitlines():
    digest, name = line.split('  ')
    assert hashlib.sha256((stock/name).read_bytes()).hexdigest() == digest
profile = stock/'odm/etc/acdbdata/ylp_sia91xx'
xml = ElementTree.parse(profile/'usecaseKvManager.xml')
g = Graphs((profile/'QRD_acdb_cal.acdb').read_bytes())
p = 4
kv = {}
for group in range(g.word('GKVT',0)):
    width, entries = g.words('GKVT',p,2)
    p += 8
    for _ in range(entries):
        *keys, off = g.words('GKVT',p,width+1)
        p += 4*(width+1)
        n, size = g.words('GKVL',off,2)
        off += 8
        assert n == width
        for j in range(size):
            *values, addr, definition = g.words('GKVL',off,n+2)
            off += 4*(n+2)
            kv[tuple(zip(keys,values))] = definition
assert p == len(g.tables['GKVT'])


def connection(data):
    size, count, *ports = data
    assert size == 4 + count*16 and len(ports) == count*4
    return set(zip(ports[::4],ports[1::4],ports[2::4],ports[3::4]))


def graph(keys):
    d = kv[tuple(sorted(keys.items()))]
    w = g.words('POOL',d,g.word('POOL',d)//4+1)
    p = 2
    subs, edges, modules = set(), set(), {}
    for _ in range(w[1]):
        sg, length = w[p:p+2]
        subs.add(sg)
        modules.update(g.instances[sg])
        row = w[p+2:p+2+length//4]
        idx = row.index(0x08001004) if 0x08001004 in row else None
        if idx is not None:
            assert row.count(0x08001004) == 1
            edges.update(connection(row[idx+1:idx+2+row[idx+1]//4]))
        p += 2+length//4
    assert p == len(w)
    joins = set()
    for i in range(g.word('SCLU',0)):
        src, dst, de, do = g.words('SCLU',4+16*i,4)
        if src not in subs or dst not in subs:
            continue
        for j in range(g.word('SCDE',de)):
            if g.word('SCDE',de+8+8*j) == 0x08001004:
                pos = g.word('SCDO',do+4+4*j)
                joins.update(connection(g.words('POOL',pos,g.word('POOL',pos)//4+1)))
    return modules, edges, joins


def keys(group):
    return {int(row.get('key'),16):int(row.get('value'),16) for row in group.findall('graph_kv')}


def chain(edges, path):
    for x, y in zip(path,path[1:]):
        assert any(u == x and v == y for u, op, v, ip in edges), (hex(x),hex(y))


vi, tx, _ = graph({0xa3000000:0xa3000009})
tap = (0x4763,1,0x424a,4)
assert vi[0x4aa5] == 0x0700100f
assert tx == {(0x4aa5,1,0x4587,2),(0x4587,1,0x4763,2),tap}
out = {}
for stream, fe, bridges, path in (
    ('DEEP_BUFFER',0x4001,[(0x4163,1,0x40b6,2),(0x40b6,1,0x4062,6),(0x4174,1,0x4012,2)],
     [0x4001,0x4002,0x4003,0x4004,0x4005,0x4018,0x401f,0x4019,0x401b,0x4163,
      0x40b6,0x4062,0x4061,0x401c,0x40e5,0x4017,0x4016,0x404f,0x4174]),
    ('LOW_LATENCY',0x40bd,[(0x4165,1,0x40c8,2),(0x40c8,1,0x40d0,6),(0x4176,1,0x4012,10)],
     [0x40bd,0x40be,0x40bf,0x40c0,0x40c1,0x40c2,0x40c3,0x40c4,0x40c6,0x4165,
      0x40c8,0x40d0,0x40cf,0x40c9,0x40ca,0x40e6,0x40cc,0x40cd,0x4057,0x4176])):
    kind = 'PAL_STREAM_'+stream
    fe_group = xml.find(f".//stream[@type='{kind}']/keys_and_values[@Direction='RX'][@Instance='1']")
    pp, = [e for e in xml.findall(".//devicepp[@id='PAL_DEVICE_OUT_SPEAKER']/keys_and_values")
           if not e.get('CustomConfig') and kind in e.get('StreamType','').split(',')]
    selection = keys(fe_group) | keys(pp)
    assert selection[0xac000000] == 0xac000002 and selection[0xa2000000] == 0xa2000001
    modules, edges, links = graph(selection)
    assert modules[fe] == 0x07001000 and links == set(bridges)
    assert modules[0x424a] == 0x1700e901 and modules[0x4023] == 0x0700100e
    assert tap in edges and (0x4617,1,0x424a,2) in edges
    chain(edges | links,path + [0x4012,0x4617,0x424a,0x418e,0x4007,0x4023])
    out[stream] = dict(instance=1, distinct_modules=len(modules), joins=len(links),
                       speaker_input_port=bridges[-1][-1], rx_port=2, vi_port=4)
print(json.dumps(dict(stock_static=out, dsp='NOT_RUN', physical_mapping='UNKNOWN'),indent=2))
