#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Generate two local PCM40 include files from the verified matching OEM ACDB."""
from hashlib import sha256
from pathlib import Path
from struct import pack, unpack_from
import sys, os

def require(condition, reason):
    if not condition:
        raise SystemExit(reason)

require(len(sys.argv) == 3, "usage: derive-acdb.py OEM-ACDB NEW-PRIVATE-DIR")
source, output = map(Path, sys.argv[1:])
root = Path(__file__).resolve().parent
require(not source.resolve().is_relative_to(root.parents[1]), "ACDB must remain outside repository")
require(not output.resolve().is_relative_to(root.parents[1]), "generated tables must remain outside repository")
data = source.read_bytes()
require(sha256(data).hexdigest() == "17e85b5dd18596361b78ead234a995b8ce1be2548397c4c6b9be7252210843c1", "unsupported ACDB digest")
p, t = 12, {}
while p < len(data):
    k, n = unpack_from("<4sI", data, p)
    require(p + 8 + n <= len(data), "truncated ACDB table")
    t[k] = data[p+8:p+8+n]
    p += 8+n

def words(table, offset, n=1):
    return unpack_from("<%dI" % n, t[table], offset)

targets = {(0x4165, 0x800113a): 4, (0x4165, 0x800115b): 44, (0x40ca, 0x800101f): 40}
result = {k:set() for k in targets}
p=0
while p < len(t[b"CDLU"]):
    width,count = words(b"CDLU",p,2)
    p+=8
    for _ in range(count):
        *keys,defs,offs,_ = words(b"CDLU",p,width+3)
        p += 4*(width+3)
        if 0xffffffff in (defs,offs): continue
        for i in range(words(b"CDDE",defs)[0]):
            key=words(b"CDDE",defs+4+i*8,2)
            if key not in targets: continue
            require(not keys,"unexpected keyed target")
            pos,=words(b"CDDO",offs+4+i*4)
            size,=words(b"POOL",pos)
            require(size==targets[key] and pos+4+size<=len(t[b"POOL"]), "unexpected record size")
            result[key].add(t[b"POOL"][pos+4:pos+4+size])
packets={}
for key, records in result.items():
    require(len(records)==1,"ambiguous ACDB record")
    body,=records
    if key==(0x40ca,0x800101f):
        require(unpack_from("<IHH",body)==(2,2,2),"unexpected 2x2 matrix")
    packet=pack("<4I",*key,len(body),0)+body
    packets[key]=packet+b"\0"*((-len(packet))%8)

def line(name, packet):
    words=unpack_from("<%dI"%(len(packet)//4),packet)
    return ("static const u32 " + name + "[] = {" + ", ".join(hex(x) for x in words) + "};\n").encode()

files={
    "spr.inc": line("spr_map",packets[0x4165,0x800113a])+line("spr_avsync",packets[0x4165,0x800115b]),
    "path.inc": (root/"pcm40-source/path.inc.in").read_bytes()+line("mix28",packets[0x40ca,0x800101f]),
}
expected={row.split()[1]:row.split()[0] for row in (root.parents[1]/"kernel/pcm40/base.sha256").read_text().splitlines()}
for name, content in files.items():
    require(sha256(content).hexdigest()==expected[name], f"{name}: historical output digest mismatch")
os.umask(0o077)
output.mkdir(mode=0o700,exist_ok=False)
for name, content in files.items():
    with (output/name).open("xb") as out:
        out.write(content)
print("PASS 2 exact local ACDB include digests")
