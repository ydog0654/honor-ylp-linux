# SPDX-License-Identifier: GPL-2.0-only
"""Derive booleans from pinned *archive files only*. No sample, ID or trim bytes exported."""
from hashlib import sha256
from pathlib import Path

import json
import re
import runpy
import sys

if not __debug__:
    raise SystemExit(2)
work, trace_file = map(Path, sys.argv[1:3])
start_byte, end_byte = map(int, sys.argv[3:5])
src = Path(__file__).resolve().parent
old = work.parent/'oem'
sys.argv = ['oem.py',str(old)]
oem = runpy.run_path(str(src/'oem.py'))
rows = oem['rows']
crc8 = oem['crc8']


def pinned(path,digest):
    assert path.is_file() and not path.is_symlink()
    raw = path.read_bytes()
    assert sha256(raw).hexdigest()==digest
    return raw


addrs = ['6b','6c','6d','6c','6b','6d']
types = [21,21,7,21,21,7]
raw = trace_file.read_bytes()
assert 0 <= start_byte < end_byte <= len(raw)
raw = raw[start_byte:end_byte]
# Restrict to one low_latency_out interval and matching timer reads.
rx = (rb'\[\s*([0-9]+)\.(\d{6})\]\[[^\n]{1,63}?\d+:(low_latency_out|POSIX timer 0)\]'
      rb'(?:\[[^\]\n]+\]\[sipa_[^\]\n]+\] )?((?:sipa_|sia91xx_|adsp_sleepmon: Audio)[^\r\n\x00]{1,170})')
records = [(int(m[1])*1000000+int(m[2]),m[3],m[4].decode('ascii').strip())
           for m in re.finditer(rx,raw,flags=0)]
assert len(records)==166 and records==sorted(records,key=lambda r:r[0])
events = iter(records)
start = records[0][0]
times = {}


def take(regex,tag=None,timer=False):
    t,thread,line = next(events)
    assert thread==(b'POSIX timer 0' if timer else b'low_latency_out')
    match = re.fullmatch(regex,line)
    # Never put observed register values into an exception.
    if not match:
        raise ValueError((t-start,line.split(':')[0]))
    if tag:
        times.setdefault(tag,[]).append(t-start)
    return match.groups()


def readback(addr):
    value, = take(f'sipa_regmap_proc_1_reg: addr:0x{addr:x}, val:0x([a-f0-9]+)')
    v = int(value,16)
    assert 0<=v<65536
    return v


def packed(table,bank):
    bits = [(bank[r[0]]>>k)&1 for r in table for k in range(15,-1,-1) if r[1]&(1<<k)]
    assert len(bits)%8==0
    return bytes(sum(bits[i+j]<<(7-j) for j in range(8)) for i in range(0,len(bits),8))


def mixer(i,val):
    take(f'sipa_mute_get: ucontrol = 0x{1-val}, channle = {i}')
    take(f'sipa_mute_set: ucontrol = {val}, channel_num = {i}','ctl_mute' if val else 'ctl_on')


def session(n):
    take(f'adsp_sleepmon: Audio: num_sessions={n},num_lpi_sessions=0,timer_pending={1-n}',
         'adsp_up' if n else 'adsp_down')


def dai(i):
    return 'sia91xx-aif-'+('1a' if i<3 else '16')+'-'+addrs[i]


def mute(i,val):
    take(f'sia91xx_mute: dai:{dai(i)},{dai(i)} mute = {val} stream = 0','mute' if val else 'unmute')
    if types[i]==21:
        if val:
            readback(1)
        take(f'sia91xx_mute: channel = {i}, boost_pin_val = {1-val}')


def trim(i,t,pos,a):
    # The masks come from the pinned SIPA firmware. Use only the register reads in this event.
    series, sums = rows(a,26),rows(a,29)
    bank = {r[0]:readback(r[0]) for r in series}
    assert len(bank)==len(series) and len(sums)==1
    assert readback(sums[0][0])==bank[sums[0][0]]
    block = packed(series,bank)
    expected, = packed(sums,bank)
    assert len(block)==(9 if t==7 else 13)
    if t==7:
        assert crc8(block)!=expected
        assert bank[0x52]==dict((r[0],r[-6]) for r in rows(a,16))[0x52]
        normalised = block[:3]+bytes([0,block[4]&4])+block[5:]
        assert crc8(normalised)==expected
        logged = take(r'sipa_regmap_check_trimming: check crc_cal, crc = 0x([a-f0-9]+), crc_cal = 0x([a-f0-9]+)!')
        assert all(int(x,16)==expected for x in logged)
    else:
        assert crc8(block)==expected
    # Substitute archived trim reads only. Other IO in Audio9 remains simulated.
    fn = oem['replay']
    env = fn.__globals__
    save = env['synthetic']
    try:
        env['synthetic'] = lambda *unused: dict(bank)
        status,code = fn(i,t,pos,a,'alternate' if t==7 else 'ok')
    finally:
        env['synthetic'] = save
    assert status==0
    return code


for i in range(6):
    mixer(i,0)
session(1)
report = []
for i,t,pos,a in oem['profiles']():
    if t!=types[i]:
        continue
    take(f'sia91xx_startup: dai:{dai(i)}, substream:subdevice #0, startup, stream = 0','startup')
    take(f'sipa_regmap_defaults: running, chip_type = {t}, channel_num = {i}')
    assert [r[0] for r in rows(a,19) if r[2]==0]==([8,8] if t==7 else [1,8,8])
    for row in rows(a,19):
        if row[2]==0:
            readback(row[0])
    take('sia91xx_smartpa_start: device start success!','started')
    code = trim(i,t,pos,a)
    report.append(dict(channel=i,role=oem['roles'][i],dai=dai(i),type=t,hardware_match=t==21,
                       trim='alternate' if t==7 else 'direct',firmware_field=code,
                       rx_slot=None,vi_pair=None,sign=None,active_limit=None,permitted=False))
for i in range(6):
    take(f'sia91xx_hw_params: dai:{dai(i)} subdevice #0 i2s rate: 48000 !!!')
    take('sia91xx_hw_params: i2s channel: 8 !!!')
    take('sia91xx_hw_params: i2s width: 32 !!!')
    take('sia91xx_hw_params: stream = 0, requested rate = 48000, sample size = 32,physical size = 32, channel num = 8','params')
for i in range(6):
    mute(i,0)
# Both getters use 0x%ld. Treat the numeric part as decimal.
assert b'ucontrol = 0x%ld, channle = %d' in (old/'module.str').read_bytes()[0x137a5:0x137a5+100]
for i,t in enumerate(types):
    take(f'sipa_status_get: ucontrol = 0x0, channle = {i}','status',True)
    take(f'sipa_chip_type_get: ucontrol = 0x{t}, channle = {i}','type',True)
session(0)
for i in range(6):
    mute(i,1)
for i in reversed(range(6)):
    mixer(i,1)
assert next(events,None) is None
assert [r['channel'] for r in report]==list(range(6))
print('PASS archived low latency path, 166 events, 64 register reads, 6 DAI 48000/32/8')
print('PASS CRC raw x4, 9196 alternate x2, archive replay status matched 6/6')
print('PASS unmute -> timer delay us',times['status'][0]-times['unmute'][-1],
      'all unmuted interval us',times['mute'][0]-times['unmute'][-1])
(work/'archive.json').write_text(json.dumps({'archive_only':True,'channels':report,'us':times},
                                             sort_keys=True,indent=2)+'\n')
# Only archive-derived evidence, no permissions or active state.
header=[]
for r in report:
    assert r['permitted'] is False and r['rx_slot'] is r['sign'] is r['vi_pair'] is None
    header.append('{%d,%d,%d,%d},'%(r['channel'],r['type'],r['firmware_field'],r['hardware_match']))
(work/'history.inc').write_text('\n'.join(header)+'\n')
