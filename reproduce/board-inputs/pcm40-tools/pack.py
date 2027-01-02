# SPDX-License-Identifier: GPL-2.0-only
"""Assemble the local low-latency speaker + feedback graph. No tuning in Git."""
if not __debug__:
    raise RuntimeError('assertions required')
import contextlib
import hashlib
import io
import json
from pathlib import Path
import runpy
import struct
import sys

audit = Path(__file__).resolve().parent
from topology import selected

out = Path(sys.argv[1]).resolve()
stock = Path(sys.argv[2]).resolve()
sys.argv = ['graph.py', str(stock)]
with contextlib.redirect_stdout(io.StringIO()):
    src = runpy.run_path(str(audit/'graph.py'))
g = src['g']
modules = src['modules'] | src['vi']
edges = sorted(e for e in src['edges'] | src['links'] | src['tx']
               if e[0] in modules and e[2] in modules)
assert len(modules) == 29 and len(edges) == 31
assert set(modules)-{e[2] for e in edges} == {0x40bd, 0x4aa5}
assert set(modules)-{e[0] for e in edges} == {0x4023}
sgs, containers, lists, props, inst = {}, {}, [], {}, {}
for kv in (src['selection'], {0xa3000000: 0xa3000009}):
    d = src['kv'][tuple(sorted(kv.items()))]
    w = g.words('POOL', d, g.word('POOL', d)//4+1)
    p = 2
    for _ in range(w[1]):
        sg, size = w[p:p+2]
        row = w[p+2:p+2+size//4]
        p += 2+size//4
        assert row[0] == 36 and row[1] == sg and row[10] == size-44
        j = 11
        while j < len(row):
            owner, param, n = row[j:j+3]
            assert owner == 1 and not n % 4
            a = row[j+3:j+3+n//4]
            j += 3 + ((n+7)//8)*2
            if param == 0x08001004:
                continue  # combined with SCLU below
            if param == 0x08001061:
                # Only inter-usecase control links in this selection.
                assert len(a) == 1+12*a[0]
                for h in range(1, len(a), 12):
                    assert a[h] not in modules or a[h+2] not in modules
                continue
            k = 1
            for _ in range(a[0]):
                start = k
                if param == 0x08001002:
                    assert a[k] == sg
                    k += 3 + 2*a[k+2]
                    lists.append(a[start:k])
                    for mid, iid in zip(a[start+3:k:2], a[start+4:k:2]):
                        assert iid not in inst
                        inst[iid] = mid
                else:
                    table = {0x08001001: sgs, 0x08001000: containers, 0x08001003: props}[param]
                    key, count = a[k:k+2]
                    k += 2
                    for _ in range(count):
                        assert not a[k+1] % 4
                        k += 2+a[k+1]//4
                    assert table.setdefault(key, a[start:k]) == a[start:k]
            assert k == len(a)
    assert p == len(w)
assert inst == modules and len(sgs) == 5 and set(props) <= set(modules)
assert all(x[0] in sgs and x[1] in containers for x in lists)
assert set(containers) == {x[1] for x in lists}


def le(*words):
    return struct.pack('<%dI' % len(words), *words)


def param(mi, pid, body):
    return le(mi, pid, len(body), 0) + body + bytes(-len(body) % 8)


def section(pid, entries):
    entries = list(entries)
    body = le(len(entries), *(w for entry in entries for w in entry))
    return param(1, pid, body + bytes(-len(body) % 8))


graph = b''.join(section(pid, items) for pid, items in (
    (0x08001001, sgs.values()), (0x08001000, containers.values()),
    (0x08001002, lists), (0x08001003, props.values()), (0x08001004, edges)))
close = param(1, 0x08001005, le(len(sgs), *sgs))
row = selected(g)[0xf5000001]
packets = dict(open_graph=graph, close_graph=close)
names = {0x1800ea05: 'model', 0x1800ea04: 'g0', 0x1800ea0d: 'g1',
         0x1800ea0e: 'g2', 0x08001026: 'enable_algo',
         0x1800ea07: 'cfg07', 0x1800ea0f: 'cfg0f'}
assert names.keys() == row.keys()
for pid in row:
    packets[names[pid]] = param(0x424a, pid, row[pid])
for ep, iid in [('source', 0x4aa5), ('sink', 0x4023)]:
    for tag in ('tdm', 'lane'):
        blob = (out.parent/'endpoints'/f'{ep}.{tag}').read_bytes()
        target, pid, n, err = struct.unpack_from('<4I', blob)
        assert target == iid and err == 0 and param(iid, pid, blob[16:16+n]) == blob
        packets[ep+'_'+tag] = blob
# Use the exact static endpoint records, then the AGM runtime override. The
# source's nominal 16 bits and later 32 bits both refer to the same MF field.
ep_names = {0x4aa5: 'source', 0x4023: 'sink'}
tags = {0x08001017:'media', 0x08001018:'factor', 0x0800106a:'lane',
        0x0800108a:'labels', 0x0800113c:'clock_cfg'}
order = {iid: [] for iid in ep_names}
at = 0
while at < len(g.tables['CDLU']):
    width, count = g.words('CDLU', at, 2)
    at += 8
    for _ in range(count):
        de, do, _ = g.words('CDLU', at + width*4, 3)
        at += (width+3)*4
        if 0xffffffff in (de, do):
            continue
        for j in range(g.word('CDDE', de)):
            iid, pid = g.words('CDDE', de+4+j*8, 2)
            if iid not in ep_names:
                continue
            pos = g.word('CDDO', do+4+j*4)
            size = g.word('POOL', pos)
            body = g.tables['POOL'][pos+4:pos+4+size]
            tag = ep_names[iid]+'_'+tags[pid]
            assert len(body) == size and tag not in order[iid]
            assert packets.setdefault(tag, param(iid, pid, body)) == param(iid, pid, body)
            order[iid].append(tag)
assert [len(a) for a in order.values()] == [5, 4]
# ylp-audio-vi/replay.py captured the exact ARM64 AGM packet including fmt=1.
for iid, ep in ep_names.items():
    packets[ep+'_agm'] = param(iid, 0x08001017, struct.pack('<IHHI', 48000, 32, 8, 1))
assert packets['sink_media'] == packets['sink_agm']
assert packets['source_media'] == param(0x4aa5, 0x08001017, struct.pack('<IHHI', 48000, 16, 8, 1))
with (out/'graph.inc').open('w') as stream:
    for name, blob in packets.items():
        assert len(blob) % 8 == 0
        print('static const u32 '+name+'[] = {', file=stream)
        for i in range(0, len(blob), 32):
            print(' '.join('0x%08x,' % w for w, in struct.iter_unpack('<I', blob[i:i+32])), file=stream)
        print('};', file=stream)
    print('#define STATIC_EP15', ', '.join('ITEM('+t+')' for seq in order.values() for t in seq), file=stream)
    print('#define PROTECTION15', ', '.join('ITEM('+names[i]+')' for i in row), file=stream)
    print('#define COUNTS15', ', '.join(str(len(x)) for x in (sgs, containers, lists, props, edges)), file=stream)
report = dict(subgraphs=len(sgs), containers=len(containers), lists=len(lists),
              modules=len(inst), edges=len(edges), props=len(props), physical_mapping='UNKNOWN',
              payloads={k: dict(bytes=len(v), sha256=hashlib.sha256(v).hexdigest()) for k, v in packets.items()})
(out/'pack.json').write_text(json.dumps(report, indent=2)+'\n')
print('assembled', len(inst), len(edges), len(graph), len(packets))
