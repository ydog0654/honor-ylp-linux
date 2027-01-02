# SPDX-License-Identifier: GPL-2.0-only
"""Replay only the archive-selected type-21 messages. No DSP connection."""
import json
from pathlib import Path
from struct import pack, unpack, unpack_from
import subprocess as sp
import sys
import tempfile
import runpy

if not __debug__:
    raise SystemExit(2)
d = Path(sys.argv[1])
audit = Path(__file__).resolve().parent
from topology import selected, get, messages, Graphs
sys.argv=['oem.py',str(d.parent/'oem')]
o=runpy.run_path(str(audit/'oem.py'))
vm,put,x,run,pal,reg=(o[key] for key in ('vm','put','x','run','pal','reg'))
channels=json.loads((d/'archive.json').read_text())['channels']
iv=o['cfg']['iv_common']
t=int(iv.get('chiptype'))
types=[q['type'] for q in channels]
targets=[i for i,kind in enumerate(types) if kind==t]
assert targets==[0,1,3,4] and t==21
# Real XML -> float division -> register arguments -> 24 byte request.
frames=[]
for i in targets:
    u=vm(pal)
    put(u,24,o['CTX'])
    put(u,21,t)
    for field,pc in [('i_ratio',0x68928),('v_ratio',0x68958)]:
        put(u,22,int(iv.get(field)))
        run(u,pc,pc+4)
    run(u,0x6956c,0x695ac)
    put(u,19,o['CTX'])
    put(u,25,i)
    run(u,0x69b98,0x69ba4)
    run(u,0x78fe8,0x79030)
    run(u,0x79034,0x790b4)
    msg=bytes(u.mem_read(x(u,0),x(u,1)))
    assert len(msg)==24 and unpack_from('<BBH',msg)==(3+i%2,1,20)
    assert x(u,2)==0x1800ea00+(3,10,11)[i//2]
    frames.append((i,x(u,2),msg))
assert len({m[4:] for _,_,m in frames})==1
acdb=o['stock']/'odm/etc/acdbdata/ylp_sia91xx/QRD_acdb_cal.acdb'
lookup=selected(Graphs(acdb.read_bytes()))
assert len(lookup)==7
seen=set()
for row in lookup.values():
    blocks=[]
    for i in range(6):
        seq=messages(row[0x1800ea00+(4,13,14)[i//2]])
        v=get(seq,3+i%2,1,20)
        assert unpack_from('<I',get(seq,3+i%2,3,32))[0]==int(i<4)
        blocks.append(v)
    assert blocks==[blocks[0]]*4+[blocks[4]]*2
    for a,b in [(blocks[0],blocks[4])]+[(v,frames[0][2][4:]) for v in blocks]:
        assert [j for j in range(0,20,4) if a[j:j+4]!=b[j:j+4]]==[4,8]
        assert min(*unpack_from('<ff',a,4),*unpack_from('<ff',b,4))>0
    seen.update(blocks)
assert len(seen)==2
print('PASS type21 indices 0/1/3/4 -> G0.0 G0.1 G1.1 G2.0, static 4+2 vs dynamic scale pair differs')
print('PASS static IV G1.0 enabled without this request, G2.0 receives request despite temperature off')
