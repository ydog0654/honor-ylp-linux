# SPDX-License-Identifier: GPL-2.0-only
"""Materialize board-only ingredients from sealed local archives. No fixture trim in the board build."""
import ast
from hashlib import sha256
from pathlib import Path
import struct
import sys
from xml.etree import ElementTree as ET

assert __debug__
out, oem_image, oem_digest = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
art = out.parent
s = art/'stock'
audit = Path(__file__).resolve().parent


def pin(p, sha):
    assert p.is_file() and not p.is_symlink() and sha256(p.read_bytes()).hexdigest() == sha


def arr(val):
    if isinstance(val, (tuple,list)):
        return '{'+','.join(map(arr,val))+'}'
    return str(val)


for rec in (audit/'INPUTS.sha256').read_text().splitlines():
    digest, name = rec.split('  ')
    pin(s/name, digest)
fw = art/'scene/private.inc'
graph = art/'graph/graph.inc'
pin(graph, '7a5ec34d27c59bafe48aa0d5d0f53df197c05e861e460d6d40878b506f889c45')
(out/'graph.inc').write_bytes(graph.read_bytes())
seq = fw.read_text().split('=',1)[1].split(';',1)[0]
recipes = ast.literal_eval(seq.replace('{','[').replace('}',']'))
assert [x[0] for x in recipes] == [21,21,7,21,21,7]
for entry in recipes:
    kind, code, n0, n1, nm, init, on, off, masks, raw, trim = entry
    assert (n0,n1,nm,len(off)) == (len(init),len(on),len(masks),3)
    assert all(row[0] <= 255 for row in init+on+off+masks)
    # 525ec/525f0 of sipa_regmap_write_sram: only type 12 has the extra writes.
    assert kind != 12
    assert len([a for a in on if a[0]==17 and a[1]==1 and a[3]]) == 1
    assert len([a for a in on if a[0]==9 and a[1]==1 and a[3]]) == 1
iv, = [line for line in fw.read_text().splitlines() if 'vi_common[6]' in line]
# Audio15 already carries the three unaltered static protection models.
cfg = ET.parse(s/'odm/etc/audio/sia91xx/sixth_wrapper_cfg.xml')
rows = cfg.find("./config_element[@name='vdd']")
assert rows.get('enable') == '1' and rows.get('battery_node').endswith('battery/voltage_now')
vdd = [[int(r.get('threshold')),[int(k) for k in r.get('ratio_value').split(',')]]
       for r in rows.findall('value_map')]
assert len(vdd)==10 and all(len(cols)==6 for th,cols in vdd)
assert all(a[0]>b[0] for a,b in zip(vdd,vdd[1:]))
# DSP 6f23f8/6f2408 stores VDD input as float. 6f246c/6f2484 returns
# the normalized input scaled back to millionths, truncated rather than rounded.
def f32(x):
    return struct.unpack('<f',struct.pack('<f',x))[0]


for row in vdd:
    assert all(0 < v <= 2**24 for v in row[1])
    row.append([int(f32(f32(v / 1000000) * 1000000)) for v in row[1]])
thermal = cfg.find("./config_element[@name='temperature']")
assert thermal.get('enable')=='1' and thermal.get('temp_node').endswith('battery/temp')
temp = [[int(r.get('threshold')),list(map(int,r.get('coeff').split(',')))]
        for r in thermal.findall('value_map')]
assert len(temp)==4 and all(len(v)==6 and 0 < min(v) <= max(v) <= 100 for _,v in temp)
assert all(a[0]>b[0] for a,b in zip(temp,temp[1:]))
# 793a0/79438/79454 copies the doubleword from file VA 20ce8 verbatim.
pal = (s/'vendor/lib64/libpal_cust.so').read_bytes()
hoc = struct.unpack_from('<2I',pal,0x20ce8)
assert struct.unpack_from('<I',pal,0x6a2f4)[0] == 0x52807d01  # mov w1,#1000
assert cfg.find("./config_element[@name='timer_cfg']").get('enable')=='1'
tab = art/'adsp.b38'
pin(tab, '979c7fdafd5d13e49b9476b104588ddce5a43520bc2c69a1f43ca024e1602aa4')
assert struct.unpack_from('<II',tab.read_bytes(),0x5b8+20*0x38)==(0xb06e4aa0,0)
oem = oem_image
pin(oem,oem_digest)
with oem.open('rb') as f:
    f.seek(0x28000)
    assert struct.unpack('<8s4I',f.read(24)) == (b'OEM_INFO',8,41,3,1056)
    f.seek(0x28000+512+0x24)
    re = struct.unpack('<6I',f.read(24))
assert all(re[:4]) and len(set(re[:4]))==4 and not any(re[4:])
for table in ['calib_range.coef','calib_range_285.coef']:
    bounds = [tuple(map(int,t.split())) for t in
              (s/'odm/etc/audio/ylp_sia91xx'/table).read_text().splitlines()]
    assert all(lo <= re[i] <= hi for i,(lo,hi,*_) in enumerate(bounds))
with (out/'banks.inc').open('w') as h:
    print('static const struct recipe banks[] =',arr([e[:9] for e in recipes])+';', file=h)
    print(iv,file=h)
    print('static const u32 hoc_words[2] =',arr(hoc)+';',file=h)
    print('static const struct temp_row thermal[] =',arr(temp)+';',file=h)
    print('static const int temp_step =',int(thermal.get('temp_step')),';',file=h)
    print('static const int vdd_step =',int(rows.get('vdd_step')),';',file=h)
    print('static const struct supply_row vdd[] =',arr(vdd)+';',file=h)
    print('static const u32 set_re[] =',arr(re[:4])+';',file=h)
print('private models=3 PA=6 SRAM-writers=0 trim-readbacks=6 IV-requests=4 R0=4 VDD-rows=10 temp-rows=4 HOC=6')
