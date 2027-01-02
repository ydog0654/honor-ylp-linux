# SPDX-License-Identifier: GPL-2.0-only
"""YLP-W00 only. Replay local code in CPU memory. No physical transport."""
from hashlib import sha256
from pathlib import Path
from struct import pack, unpack_from
import subprocess as sp
import sys
from xml.etree import ElementTree as ET
import zlib

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn import arm64_const as reg

if not __debug__:
    raise SystemExit(2)
audit = Path(__file__).resolve().parent
d = Path(sys.argv[1]).resolve()
stock = d.parent/'stock'
sp.run(['sha256sum','--quiet','-c',audit/'INPUTS.sha256'], cwd=stock, check=True)
module = (d/'module.text').read_bytes()
assert sha256(module).hexdigest() == 'ba3eff27df227619a17f3b909c191e61a5412a27e62ff901e2d5aabb56cc4887'
pal = (stock/'vendor/lib64/libpal_cust.so').read_bytes()
fw = (stock/'odm/firmware/sipa.bin').read_bytes()
BASE, CTX, SP = 0x200000, 0x190000, 0x310000
roles = ['main-right', 'sec-right', 'third-right', 'sec-left', 'main-left', 'third-left']


def words(off, n):
    return unpack_from(f'<{n}I',fw,off)


assert words(0,2) == (zlib.crc32(fw[4:]), 0x10005)
assert words(0x168,1)[0] == len(fw)-0x16c
assert words(8,8) == (1,)*6+(0,0)
cfg = {e.get('name'): e for e in ET.parse(stock/'odm/etc/audio/sia91xx/sixth_wrapper_cfg.xml').findall('config_element')}
assert int(cfg['iv_common'].get('chiptype')) == 21
prefix = [cfg['sipa_ctl_prefix'].get(f'spkr_{i}_ctl') for i in range(6)]
assert prefix == [f'Spkr_ch_{i}' for i in range(6)]
mixer = ET.parse(stock/'odm/etc/acdbdata/ylp_sia91xx/mixer_paths.xml')
for i, role in enumerate(roles):
    path = mixer.find(f".//path[@name='speaker-{role}']")
    assert [c.get('name') for c in path.findall('ctl') if c.get('name').endswith(' Sipa Mute')
            and c.get('value') == 'Off'] == [prefix[i]+' Sipa Mute']


def profiles():
    for i in range(6):
        off,n,z = words(0x28+i*12,3)
        assert z == 192 and n == (1 if i in (2,5) else 2)
        for j in range(n):
            pos = off+j*z
            a = words(0x16c+pos,48)
            assert a[0] == (7 if n == 1 else 20+j) and a[1:3] == (8,16)
            assert a[25] == 8 and a[35:41] == (0,)*6 and a[46:48] == (0,0)
            yield i, a[0], pos, a


def rows(a,p):
    off,n,z = a[p:p+3]
    assert z == {4:8,16:32}.get(p,44)
    return [words(0x16c+off+j*z,z//4) for j in range(n)]


def vm(src):
    u = Uc(UC_ARCH_ARM64,UC_MODE_ARM)
    u.mem_map(0,0x400000)
    u.mem_write(0,src)
    u.reg_write(reg.UC_ARM64_REG_SP,SP)
    put(u,29,SP+0x800)
    return u


def put(u,i,val):
    u.reg_write(getattr(reg,'UC_ARM64_REG_X'+str(i)),val)


def x(u,i):
    return u.reg_read(getattr(reg,'UC_ARM64_REG_X'+str(i)))


def run(u,start,end):
    try:
        u.emu_start(start,end,count=24000)
    except Exception:
        print('STOP',hex(start),hex(u.reg_read(reg.UC_ARM64_REG_PC)),flush=True)
        raise
    assert u.reg_read(reg.UC_ARM64_REG_PC) == end, hex(u.reg_read(reg.UC_ARM64_REG_PC))


def stub(u,pc,rc=0):
    put(u,0,rc & 0xffffffff)
    u.reg_write(reg.UC_ARM64_REG_PC,pc+4)


def crc8(b):
    crc = 0
    for byte in b:
        crc ^= byte
        for _ in range(8):
            crc = (crc>>1) ^ (0x8c if crc&1 else 0)
    return crc


def synthetic(a,mode):
    # Fill just the selected eFuse bits in descending order, as in the driver.
    # Never consume or produce a real chip identity or a real trim block.
    bits = [(r[0],b) for r in rows(a,26) for b in reversed(range(16)) if (r[1]>>b)&1]
    size = 9 if a[0]==7 else 13
    assert len(set(bits)) == len(bits) == 8*size
    block = bytes(19+i*11 for i in range(size))
    alternate = block[:3]+bytes([0,block[4]&4])+block[5:]
    sums = (crc8(block),crc8(alternate))
    assert sums[0] != sums[1]
    result = {'ok':sums[0], 'sticky':sums[0], 'alternate':sums[1]}.get(mode,sums[0]^1)
    assert mode in ('ok','alternate','sticky') or result not in sums
    crc_row, = rows(a,29)
    check = [(crc_row[0],b) for b in reversed(range(16)) if (crc_row[1]>>b)&1]
    assert len(check)==8 and not set(check).intersection(bits)
    bank = {}
    for j,(addr,k) in enumerate(bits+check):
        v = block[j//8] if j < 8*size else result
        bank[addr] = bank.get(addr,0) | (((v>>(7-j%8))&1)<<k)
    return bank


def replay(i,t,pos,a,mode,scene=0):
    assert words(0x16c+pos,48) == a
    u = vm(module)
    bank = {}
    u.mem_write(BASE,fw[0x16c:])
    u.mem_write(CTX+0x20,pack('<I',t))
    u.mem_write(CTX+0x1c0,pack('<QII',0x1a0000,scene,i))
    u.mem_write(CTX+0x1dc,bytes([int(mode=='sticky')]))
    writes,reads,trace = [],[],[]
    phase = ''
    def hook(v,pc,*_):
        if pc in (0x51254,0x51438,0x516c0,0x51af0):
            assert (x(v,0),x(v,1)) == (i,t)
            v.mem_write(x(v,2),pack('<48I',*a))
            stub(v,pc,BASE)
        elif pc in (0x523e8,0x52470,0x524d0):
            addr = x(v,1)
            reads.append((phase,addr))
            if phase=='trim' and mode=='io' and not trace:
                trace.append('read_error')
                stub(v,pc,-5)
                return
            # Synthetic chip-id/status checks use this row's predicate.
            data = bank.get(addr,0)
            if pc==0x52470:
                data = unpack_from('<I', v.mem_read(x(v,19)+20+4*scene,4))[0]
            v.mem_write(x(v,2),pack('<I',data))
            stub(v,pc)
        elif pc in (0x51298,0x52508):
            addr,value = x(v,1),x(v,2)
            writes.append((phase,addr,value))
            if mode=='bad_write' and phase=='trim':
                trace.append('write_error')
                stub(v,pc,-5)
            else:
                bank[addr]=value
                stub(v,pc)
        elif pc in (0x51228,0x51b08,0x51f14,0x51f34,0x51f68,0x51fb8,0x51fe4,
                    0x5202c,0x5208c,0x521d8,0x52224,0x52254,0x52430,0x52458,
                    0x524b4,0x52540,0x51608,0x51638):
            stub(v,pc)
        elif pc in (0x51df4,0x51f70,0x51f90,0x51ff4,0x52008):
            trace.append(pc)
        elif pc == 0x52304:
            assert phase in ('on','off','trim')
        elif module[pc:pc+4]==b'\0\0\0\x94':
            raise RuntimeError(f'unexpected external call {pc:x}')
    u.hook_add(UC_HOOK_CODE,hook)
    def call(start,end,args):
        u.reg_write(reg.UC_ARM64_REG_SP,SP)
        for k,v in enumerate(args):
            put(u,k,v)
        run(u,start,end)
        return x(u,0)
    phase = 'init'
    call(0x5119c,0x513ac,(0x1a0000,t,scene,i))
    assert [(r[0],r[2+scene]) for r in rows(a,16)] == [(r[1],r[2]) for r in writes]
    phase = 'on'
    assert call(0x513bc,0x5154c,[CTX]) == 1
    ch, = [(stage,value) for stage,addr,value in writes if addr==0x15]
    stage,word = ch
    route = (word&7,(word>>8)&7)
    want = [3,1,5,0,2,4][i]
    assert route == (want,want) and stage==('on' if t==7 else 'init')
    assert (word & ~0x707) == 0x808
    phase = 'trim'
    # Model the sampled trim values separately from normal initialization.
    sample = synthetic(a,mode)
    if t==7:
        assert [r[0] for r in rows(a,16)[-3:]] == [0x6e,0x52,0x6e]
        assert bank[0x52] & 4 and [r[0] for r in rows(a,26)][2]==0x52
        if mode=="alternate":
            sample[0x52] = bank[0x52]
    bank.update(sample)
    call(0x51a68,0x5205c,[CTX])
    # Follow the OEM getter using a synthetic kcontrol pointer chain.
    for ptr,off in [(0x140000,0x80),(0x141000,0x18),(0x142000,0x98)]:
        u.mem_write(ptr+off,pack('<Q',CTX if ptr==0x142000 else ptr+0x1000))
    call(0x4d044,0x4d09c,[0x140000,0x144000])
    status = unpack_from('<Q',u.mem_read(0x144048,8))[0]
    assert status == int(mode in ('bad','bad_write'))
    assert (0x51f90 in trace) == (t==7 and mode in ('alternate','bad','bad_write'))
    assert (0x51df4 in trace)==(mode!='io')
    assert (0x52008 in trace)==bool(status)
    assert ('write_error' in trace)==(mode=='bad_write')
    fallback = [p for s,p,_ in writes if s=='trim']
    assert fallback == ([0x23] if mode=='bad_write' else [0x23,0x2b] if status else [])
    assert 0x15 not in fallback
    phase = 'off'
    assert call(0x51644,0x517d4,[CTX]) == 1
    assert not any(addr==0x15 and p=='off' for p,addr,value in writes)
    return status,route[0]


def chip_ids():
    ro = (d/'module.ro').read_bytes()
    assert sha256(ro).hexdigest() == '041bf5ae2a97e386d9a2a2b5d4491468ac3c4c127f1c4f539dfc8f5200d35f5f'
    expected = {7:(6,[(0x6190,0x6191),(0x6200,0x6200)]),
                20:(0,[(0x3b00,0x3b01)]), 21:(0,[(0x3b80,0x3b82)])}
    for i,t,_,a in profiles():
        regnum,ranges = expected[t]
        assert a[3] == 0 and rows(a,4) == ([(0x3b00,0x3b00)] if t==20 else ranges)
        entry = unpack_from('<13I',ro,0xbd88+52*t)
        assert entry[:4] == (t,8,16,regnum)
        assert entry[12] == len(ranges) and list(zip(entry[4:4+2*entry[12]:2],
                                                    entry[5:5+2*entry[12]:2])) == ranges
    for t,(addr,ranges) in expected.items():
        u = vm(module)
        u.mem_write(BASE,ro)
        calls = []
        def probe(v,pc,*_):
            if pc==0x5107c:
                put(v,10,BASE+0xbd88)  # .rodata relocation
            elif pc==0x51094:
                calls.append(x(v,1))
                v.mem_write(x(v,2),pack('<I',reply))
                stub(v,pc)
            elif pc==0x51184:
                stub(v,pc)
        u.hook_add(UC_HOOK_CODE,probe)
        for reply in [0xffff]+[x for pair in ranges for x in pair]:
            put(u,0,CTX)
            put(u,2,t)
            run(u,0x51034,0x51158)
            assert calls.pop()==addr and (x(u,0)==0)==(reply!=0xffff)
    print('PASS module ID predicate all three types, 9196 address and 5118 range differ from sipa.bin')


def irq():
    for flags,enabled,active in [(0x80,0,False),(0x81,0x80,True)]:
        u = vm(module)
        put(u,19,CTX)
        u.mem_write(CTX+0x180,pack('<Q',0x220000))
        reads,writes,events = [],[],[]
        def hook(v,pc,*_):
            if pc in (0x4ea90,0x4eab8,0x4eb20):
                reads.append(x(v,1))
                v.mem_write(x(v,2),pack('<I',{0xa:flags,0x11:enabled,8:0}[x(v,1)]))
            elif pc==0x4eb00:
                events.append('report')
            elif pc==0x4eb40:
                writes.append((x(v,1),x(v,2)))
            elif pc not in (0x4eaa8,0x4eae4,0x4eb0c,0x4eb30):
                return
            stub(v,pc)
        u.hook_add(UC_HOOK_CODE,hook)
        run(u,0x4ea84,0x4eb44)
        assert reads == [10,17]+([8] if active else [])
        assert events == (['report'] if active else [])
        assert writes == ([(9,flags)] if active else [])
    print('PASS IRQ enabled overlap triggers report and raw acknowledgement, no mute call in handler')


def pilot(i):
    u = vm(pal)
    put(u,0,i)
    put(u,1,0)
    run(u,0x79638,0x7967c)
    run(u,0x79680,0x7970c)
    assert (x(u,1),x(u,2)) == (36,[0x1800ea03,0x1800ea0a,0x1800ea0b][i//2])
    assert unpack_from('<BBHH',u.mem_read(x(u,0),6)) == (i%2,0x3d,32,0)


def pal_path(types, indicators):
    u = vm(pal)
    put(u,0,CTX)
    u.mem_write(CTX+4,pack('<I',6))
    u.mem_write(CTX+0x7a4,pack('<I',21))
    u.mem_write(CTX+0x7ac,b'\1')
    for j,p in enumerate(prefix):
        u.mem_write(0xaea5c+16*j,p.encode()+b'\0')
    stop,common,queries = [],[],[]
    def hook(v,pc,*_):
        i = x(v,25)
        if pc in (0x699f0,0x69a9c,0x69a2c,0x69ad8):
            stub(v,pc,1)
        elif pc in (0x69a20,0x69acc):
            assert x(v,4)==0xaea5c+16*i
            name = bytes(v.mem_read(x(v,5),20)).split(b'\0')[0]
            assert name == (b'Sipa Status' if pc==0x69a20 else b'Sipa Type')
            queries.append(i)
            stub(v,pc)
        elif pc==0x69a38:
            stub(v,pc,indicators[i])
        elif pc==0x69ae4:
            stub(v,pc,types[i])
        elif pc in (0x69a8c,0x69b44,0x69b6c):
            stub(v,pc)
        elif pc==0x69b88:
            assert x(v,0)==i and x(v,1)==0
            stop.append(i)
            pilot(i)
            stub(v,pc,-1)
        elif pc==0x69ba4:
            assert x(v,0)==i
            common.append(i)
            stub(v,pc,-1)
    u.hook_add(UC_HOOK_CODE,hook)
    run(u,0x69994,0x69bac)
    assert stop==[i for i,s in enumerate(indicators) if s&1]
    assert common==[i for i,t in enumerate(types) if t==21]
    assert queries==[j//2 for j in range(12)]
    assert bytes(u.mem_read(CTX+0x28,6))==bytes(1-(v&1) for v in indicators)
    assert not u.mem_read(CTX+0x7ac,1)[0]


def extra():
    from unicorn import UC_HOOK_MEM_READ
    strings = (d/'module.str').read_bytes()
    def cstr(offset):
        return strings[offset:].split(b'\0',1)[0]
    assert cstr(0x12c75) == b'channel_num'
    offsets = (0x8955,0x1207e,0x9449,0xd801,0x7e8,0x31f8)
    assert [cstr(x) for x in offsets] == [b'Spkr_ch_%d Sipa '+suffix for suffix in
        (b'Power',b'Audio Scene',b'Pvdd Limit',b'Status',b'Type',b'Mute')]
    for i,t,_,_ in profiles():
        u = vm(module)
        u.mem_write(BASE+0x108,fw)
        u.mem_write(BASE-8,pack('<Q',BASE))
        put(u,8,BASE-8)
        put(u,3,i)
        put(u,1,SP+8)
        run(u,0x507bc,0x507e8)
        data = bytes(u.mem_read(SP+8,28))
        assert data == fw[136+28*i:164+28*i] and unpack_from('<4I',data,12)==(0,2,0,1)
        put(u,19,CTX)
        u.mem_write(CTX+0x20,pack('<I',t))
        u.mem_write(CTX+0x1cc,pack('<I',i))
        accesses = []
        def read(v,kind,address,size,*_):
            accesses.append((address-SP-8,size))
        def hook(v,pc,*_):
            if pc==0x4b9f8:
                put(v,10,BASE-16)
            elif pc==0x4ba38:
                stub(v,pc)
        u.hook_add(UC_HOOK_CODE,hook)
        u.hook_add(UC_HOOK_MEM_READ,read,begin=SP+8,end=SP+35)
        run(u,0x4b9e8,0x4b99c)
        assert accesses == [(16,4)] and x(u,0)==0
        assert u.mem_read(CTX+0x1d4,4)==data[16:20]==u.mem_read(BASE-16,4)
    print('PASS all profiles: extra copied, only port word read by pending action, final flag unused')


def main():
    extra()
    chip_ids()
    observed = {}
    for i,t,pos,a in profiles():
        for mode in ['ok','bad','sticky','io','bad_write']+(['alternate'] if t==7 else []):
            result,idx = replay(i,t,pos,a,mode)
            observed[i,t,mode] = result
        # Confirm the selector survives every scene, without exporting any gains.
        p = 19 if t==7 else 16
        target, = [r for r in rows(a,p) if r[0]==0x15]
        assert len(set(target[-6:])) == 1
        print('PASS channel',i,roles[i],'type',t,'field',idx,
              'step',('on' if t==7 else 'init'),'trim bits',(72 if t==7 else 104))
    print('PASS CRC match, stale bit cleared, alternate 9196 check, mismatch, failed fallback, early read error')
    for family in (20,21):
        types = [7 if i in (2,5) else family for i in range(6)]
        for mode in ('ok','bad','io','bad_write'):
            pal_path(types,[observed[i,t,mode] for i,t in enumerate(types)])
        for idx in range(6):
            pal_path(types,[observed[i,t,'bad' if i==idx else 'ok'] for i,t in enumerate(types)])
    print('PASS 20 PAL runs, invalid trim -> pilot off on same ordinal, VI common by type independently')
    irq()


if __name__ == '__main__':
    main()
