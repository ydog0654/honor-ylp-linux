# SPDX-License-Identifier: GPL-2.0-only
"""One OEM playback interval. Never publish trim bytes, register words or tuning."""
from pathlib import Path
import hashlib
import json
import re
import sys
from struct import unpack_from

assert __debug__
dest, raw_file = map(Path, sys.argv[1:3])
start_byte, end_byte = map(int,sys.argv[3:5])
audit = Path(__file__).resolve().parent
art = dest.parent


def pinned(p, expected):
    data = p.read_bytes()
    assert hashlib.sha256(data).hexdigest() == expected, p.name
    return data


def array(data):
    return '{'+','.join(map(str,data))+'}'


def block(rows):
    return '{'+','.join(array(r) for r in rows)+'}'


# Reuse the exact original PAL execution up to frame construction, not its DSP stand-in.
vi = audit/'iv.py'
source = vi.read_text()
sys.argv = ['vi',str(art/'trace')]
ns = dict(__file__=str(vi))
exec(compile(source,str(vi),'exec'),ns)
o, archive, requests = ns['o'], ns['channels'], ns['frames']
raw = raw_file.read_bytes()
assert 0 <= start_byte < end_byte <= len(raw)
raw = raw[start_byte:end_byte]
pattern = rb'\[\s*(\d+)\.(\d{6})\]\[[^\n]{1,63}?\]\(\d+\)\[\d+:([^\]\r\n]+)\](?:\[[^\]\n]+\]\[sipa_[^\]\n]+\] )?([^\r\n\0]+)'
window = [(int(s)*1000000 + int(us),task,msg.decode('ascii',errors='replace').strip())
          for s,us,task,msg in re.findall(pattern,raw)]
a = [(t,who,m) for t,who,m in window if who in (b'low_latency_out',b'POSIX timer 0')
     and m.startswith(('sia91xx_', 'sipa_', 'adsp_sleepmon: Audio'))]
assert len(a)==166
assert all(p[0]<=q[0] for p,q in zip(a,a[1:]))
first = a[0][0]
def stamp(n):
    return a[n][0]-first


def find(s):
    i, = [n for n,(_,_,v) in enumerate(a) if s in v]
    return i


def readseq(start,stop):
    return [(int(addr,16),int(v,16)) for _,_,line in a[start:stop]
            for addr,v in re.findall('sipa_regmap_proc_1_reg: addr:0x([a-f0-9]+), val:0x([a-f0-9]+)',line)]


# Do not match unrelated network RX or panel CLK. Any new relevant record needs review.
possible = re.compile(r'\b(?:sipa|spkr|amp|ag[m]|afe|pvdd|TDM|v_sense|i_sense|VI|IV|SetRe|slot|limiter|feedback)\b|1800ea[0-9a-f]{2}|iv_common|iv_feedback|speaker.prot',re.I)
assert not any(possible.search(m) for _,_,m in window)
stop_dsp = find('Audio: num_sessions=0')
rows = o['rows']
profiles = [(i,t,pos,p) for i,t,pos,p in o['profiles']() if t in (7,21)]
out, summary = [], []
trace = []
# Compare the generated I2C transactions with actual CPU instructions for each profile.
def collect(frame,event,arg):
    if event=='return' and frame.f_code is o['replay'].__code__:
        trace.append(frame.f_locals['writes'][:])


for i,t,pos,p in profiles:
    r = archive[i]
    dai = r['dai']
    assert r['type']==t and r['channel']==i and r['permitted'] is False
    start = find('startup: dai:'+dai+',')
    started = next(n for n in range(start,len(a)) if 'device start success' in a[n][2])
    end = find('startup: dai:'+archive[i+1]['dai']+',') if i!=5 else find('hw_params: dai:'+archive[0]['dai']+' ')
    assert a[start+1][2].endswith(f'chip_type = {t}, channel_num = {i}')
    before = readseq(start,started)
    trim = readseq(started,end)
    assert [addr for addr,_ in before]==[v[0] for v in rows(p,19) if v[2]==0]
    assert [addr for addr,_ in trim]==[v[0] for v in rows(p,26)+rows(p,29)]
    hw = find('hw_params: dai:'+dai+' ')
    assert 'stream = 0, requested rate = 48000, sample size = 32,physical size = 32, channel num = 8' in a[hw+3][2]
    on,off = (find('dai:'+dai+','+dai+f' mute = {v} stream = 0') for v in (0,1))
    status = find(f'sipa_status_get: ucontrol = 0x0, channle = {i}')
    typ = find(f'sipa_chip_type_get: ucontrol = 0x{t}, channle = {i}')
    assert start<started<hw<on<status<typ<stop_dsp<off
    assert a[status][1]==a[typ][1]==b'POSIX timer 0'
    after = readseq(off,off+(3 if t==21 else 1))
    if t==21:
        assert before[0][0]==1 and len(after)==1 and [v&15 for addr,v in before+after if addr==1]==[0,5]
        for n,level in [(on+1,1),(off+2,0)]:
            assert a[n][2].endswith(f'channel = {i}, boost_pin_val = {level}')
    else:
        assert not after
    assert not any(addr==0x15 for addr,_ in before+trim+after)
    defaults = [(v[0],v[2]) for v in rows(p,16)]
    def commands(idx):
        assert all(v[3]==65535 and v[2] in (0,1,2) for v in rows(p,idx))
        return [(v[0],v[2],v[1],v[5],v[4]) for v in rows(p,idx)]
    oncmd, offcmd = commands(19), commands(22)
    assert len(defaults) <= 28 and len(oncmd)<=10 and len(offcmd)==3
    assert p[35:41]==(0,)*6
    sys.setprofile(collect)
    try:
        rc, code = o['replay'](i,t,pos,p,'alternate' if t==7 else 'ok')
    finally:
        sys.setprofile(None)
    assert rc==0 and code==r['firmware_field']
    assert trace[i]==[('init',addr,v) for addr,v in defaults]+[
        (kind,addr,v) for kind,cmd in [('on',oncmd),('off',offcmd)] for addr,op,mask,v,_ in cmd if op==1]
    masks = [(v[0],v[1]) for v in rows(p,26)+rows(p,29)]
    assert len(masks)==len(trim)<=8
    out.append('{'+','.join([str(t),str(code),str(len(defaults)),str(len(oncmd)),str(len(masks)),
               block(defaults),block(oncmd),block(offcmd),block(masks),block(before),block(trim)])+'}')
    summary.append(dict(control=i,role=r['role'],dai=dai,type=t,offset_us=dict(
        startup=stamp(start),start_report=stamp(started),params=stamp(hw),unmute=stamp(on),
        status=stamp(status),type=stamp(typ),dsp_down=stamp(stop_dsp),mute=stamp(off),
        active_read=stamp(off+1) if t==21 else None,boost_low=stamp(off+2) if t==21 else None),
        init=len(defaults),startup=len(oncmd),off=len(offcmd),trim=r['trim'],profile_field=code,
        pal_iv_logical=[i//2,i%2] if t==21 else None,
        physical_slot=None,vi_signed_pair=None,setre_applied=None,active_limit=None,
        pvdd=None,stop_verified=None,release=False))
assert len(trace)==len(summary)==6
print('archive thread events',len(a),'all threads',len(window),'OEM ARM64 transaction traces',len(trace))
(dest/'scene.json').write_text(json.dumps(summary,indent=2)+'\n')
# Local kernel fixture only. No OEM programming/identity material in the Git tree.
header=['static const struct recipe banks[6]={'+',\n'.join(out)+'};']
for name,digest in [
    ('sink.tdm','66c1859499bb1a48a63dee4f85e0d4e1828dfd65d4022eb07ca1b6fc8ebc726c'),
    ('source.tdm','778cde40d683981ac7c4e94345137bc04fc8b9a4d1565ed87c0dfdce25443488'),
    ('sink.lane','f21947e7d0bd8aeca929b63398dc4408a828349c8cf58521557a7c55cea18db2'),
    ('source.lane','96bfc9a5f48982d93caec83a90eba6cc6deb8af9598db7a2e6b590ea20a092fe')]:
    header.append('static const u8 '+name.replace('.','_')+'[]='+array(pinned(art/'endpoints'/name,digest))+';')
header.append('static const u8 vi_common[6][24]={'+','.join(f'[{i}]='+array(msg) for i,_,msg in requests)+'};')
# CKV 1..5 are equal in this database. Do not choose a live CKV for the board.
tables=ns['lookup']
row=tables[0xf5000001]
assert all(tables[0xf5000000+i]==row for i in range(2,6))
assert unpack_from('<I',row[0x08001026])[0]==1 and unpack_from('<I',row[0x1800ea05])[0]==1
for g,pid in enumerate((4,13,14)):
    data=row[0x1800ea00+pid]
    seq=ns['messages'](data)
    assert len(seq)==138
    for side in range(2):
        for cmd,size in [(0x2f,60),(0x36,36),(0x37,20),(0x39,24)]:
            body=ns['get'](seq,side,cmd,size)
            if cmd!=0x39:
                assert unpack_from('<H',body)[0]==1
    header.append(f'static const u8 nominal{g}[]='+array(data)+';')
header.append('static const u8 interface_cfg[]='+array(row[0x1800ea05])+';')
(dest/'private.inc').write_text('\n'.join(header)+'\n')
print('local-only: 6 recipes, VA 2 x (48+24), nominal 3 x 138 ordered entries, IV requests 4')
