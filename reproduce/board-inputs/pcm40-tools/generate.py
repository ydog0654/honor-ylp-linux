#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Build PCM40 private inputs offline, from pinned stock and the target unit's own backup."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import tempfile

if not __debug__:
    raise SystemExit('assertions required')
HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2]
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--inputs', required=True, type=Path, help='directory with stock/ and optionally adsp.b38')
p.add_argument('--output', required=True, type=Path)
p.add_argument('--graph-only', action='store_true', help='only graph.inc, path.inc and spr.inc')
p.add_argument('--trace', type=Path, help='same physical unit original Android bootfail_info.img')
p.add_argument('--trace-sha256', help='SHA-256 from your own backup manifest')
p.add_argument('--trace-range', nargs=2, type=int, metavar=('START', 'END'))
p.add_argument('--oeminfo', type=Path, help='same physical unit original Android oeminfo.img')
p.add_argument('--oeminfo-sha256', help='SHA-256 from your own backup manifest')
p.add_argument('--objcopy', default='llvm-objcopy')
a = p.parse_args()
out = a.output.resolve()
inp = a.inputs.resolve()
if out.exists() or out.is_relative_to(REPO) or inp.is_relative_to(REPO) or not inp.is_dir():
    p.error('inputs and new output must be outside the checkout')
os.umask(0o077)
def sha(file):
    h = hashlib.sha256()
    with file.open('rb') as f:
        for block in iter(lambda: f.read(1024*1024), b''):
            h.update(block)
    return h.hexdigest()
def check(file, digest):
    if not file.is_file() or file.is_symlink() or sha(file) != digest:
        raise SystemExit('missing or different local input: ' + file.name)
def call(script, *args):
    subprocess.run([sys.executable, '-B', str(HERE / script), *map(str, args)], check=True)
pins = dict((name,digest) for digest,name in (r.split('  ') for r in (HERE/'INPUTS.sha256').read_text().splitlines()))
for name,digest in pins.items():
    check(inp/'stock'/name,digest)
if a.graph_only:
    if any((a.trace, a.trace_sha256, a.trace_range, a.oeminfo, a.oeminfo_sha256)):
        p.error('graph-only does not accept device-specific data')
else:
    if not all((a.trace, a.trace_sha256, a.oeminfo, a.oeminfo_sha256)):
        p.error('provide own stock trace and OEMINFO with their original backup hashes')
    for file,digest in ((a.trace,a.trace_sha256),(a.oeminfo,a.oeminfo_sha256)):
        if file.resolve().is_relative_to(REPO):
            p.error('private inputs must be outside checkout')
        check(file,digest)
    check(inp/'adsp.b38','979c7fdafd5d13e49b9476b104588ddce5a43520bc2c69a1f43ca024e1602aa4')
    candidates = list(runpy.run_path(str(HERE/'find-trace.py'))['ranges'](a.trace.read_bytes()))
    if a.trace_range:
        bounds = tuple(a.trace_range)
        if bounds not in candidates:
            p.error('range is not a complete candidate from find-trace.py')
    elif len(candidates) == 1:
        bounds = candidates[0]
    else:
        p.error(f'{len(candidates)} complete candidate intervals; select one using find-trace.py, or obtain matching own backup evidence')
    # Fail early before extracting any private data if the dependency is missing.
    import unicorn
with tempfile.TemporaryDirectory(prefix='.pcm40-build-', dir=out.parent) as tmp:
    w = Path(tmp)
    for sub in ('endpoints','graph','oem','trace','scene','output'):
        (w/sub).mkdir()
    shutil.copytree(inp/'stock',w/'stock')
    acdb = w/'stock/odm/etc/acdbdata/ylp_sia91xx/QRD_acdb_cal.acdb'
    call('endpoints.py',w/'endpoints',acdb)
    call('pack.py',w/'graph',w/'stock')
    subprocess.run([sys.executable,'-B',str(HERE.parent/'derive-acdb.py'),str(acdb),str(w/'acdb')],check=True)
    for name in ('path.inc','spr.inc'):
        shutil.copyfile(w/'acdb'/name,w/'output'/name)
    if not a.graph_only:
        shutil.copyfile(inp/'adsp.b38',w/'adsp.b38')
        # All vendor instructions replay only in Unicorn; no device/transport.
        module = w/'stock/vendor_dlkm/lib/modules/snd-audio-cust.ko'
        subprocess.run([a.objcopy,'--dump-section=.text='+str(w/'oem/module.text'),
                        '--dump-section=.rodata='+str(w/'oem/module.ro'),
                        '--dump-section=.rodata.str1.1='+str(w/'oem/module.str'),str(module),os.devnull],check=True)
        call('trace.py',w/'trace',a.trace,*bounds)
        call('scene.py',w/'scene',a.trace,*bounds)
        call('inputs.py',w/'output',a.oeminfo,a.oeminfo_sha256)
        call('nominal.py',w/'output')
        check(a.trace,a.trace_sha256)
        check(a.oeminfo,a.oeminfo_sha256)
    else:
        shutil.copyfile(w/'graph/graph.inc',w/'output/graph.inc')
    names = {'graph.inc','path.inc','spr.inc'} | (set() if a.graph_only else {'banks.inc','nominal.h'})
    outputs = {name: sha(w/'output'/name) for name in sorted(names)}
    historical = {name:digest for digest,name in (r.split() for r in (REPO/'kernel/pcm40/base.sha256').read_text().splitlines())}
    differences = sorted(name for name,digest in outputs.items() if digest != historical[name])
    if any(name != 'banks.inc' for name in differences):
        raise SystemExit('non-calibration input differs from pinned historical build')
    receipt = {'historical_match':not differences,
               'stock_sha256':pins, 'outputs_sha256':outputs, 'differences':differences,
               'hardware_validated':False}
    if not a.graph_only:
        receipt.update(trace_sha256=a.trace_sha256, oeminfo_sha256=a.oeminfo_sha256,
                       trace_range=list(bounds), adsp_sha256=sha(w/'adsp.b38'),
                       local_unicorn_version=unicorn.__version__)
    (w/'output/LOCAL-RECEIPT.json').write_text(json.dumps(receipt, indent=2)+'\n')
    (w/'output').rename(out)
print(f'PASS {len(outputs)} local inputs generated; historical match: {not differences}')
if differences:
    print('Different unit: do not use the historical assemble/build manifests or flash this output.')
