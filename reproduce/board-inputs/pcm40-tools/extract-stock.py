#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Extract only pinned PCM40 inputs from personally obtained, offline EROFS images."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2]
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--odm', type=Path, required=True)
p.add_argument('--vendor', type=Path, required=True)
p.add_argument('--vendor-dlkm', type=Path, required=True)
p.add_argument('--modem', type=Path, help='Optional modem partition containing adsp.b38')
p.add_argument('--output', type=Path, required=True)
p.add_argument('--dump-erofs', default='dump.erofs')
a = p.parse_args()
parts = {'odm': a.odm, 'vendor': a.vendor, 'vendor_dlkm': a.vendor_dlkm}
for file in [*parts.values(), *([a.modem] if a.modem else [])]:
    if not file.is_file() or file.is_symlink() or file.resolve().is_relative_to(REPO):
        p.error('supply ordinary local images outside the checkout')
out = a.output.resolve()
if out.exists() or out.is_relative_to(REPO):
    p.error('output must be new and outside the checkout')
os.umask(0o077)
def extract(image, name, dest, digest):
    dest.parent.mkdir(parents=True, exist_ok=True)
    with dest.open('xb') as f:
        subprocess.run([a.dump_erofs, '--cat', '--path=/' + name, str(image)],
                       stdout=f, check=True)
    if hashlib.sha256(dest.read_bytes()).hexdigest() != digest:
        raise SystemExit('unsupported stock input: ' + name)
with tempfile.TemporaryDirectory(prefix='.pcm40-stock-', dir=out.parent) as tmp:
    stage = Path(tmp) / 'input'
    stage.mkdir()
    for row in (HERE / 'INPUTS.sha256').read_text().splitlines():
        digest, name = row.split('  ')
        part, rel = name.split('/', 1)
        extract(parts[part], rel, stage / 'stock' / name, digest)
    if a.modem:
        extract(a.modem, 'image/adsp.b38', stage / 'adsp.b38',
                '979c7fdafd5d13e49b9476b104588ddce5a43520bc2c69a1f43ca024e1602aa4')
    stage.rename(out)
print('PASS pinned stock files extracted locally')
