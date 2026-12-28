#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Extract matching SP4 shared firmware from lawfully accessible ordinary files.
Never reads a block device, decrypts, changes verification or writes a device.
All extracted bytes and checksums leave this repository in an owner-only output.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
HAL = 'lib64/libafehalT174BJ3200.so'
HAL_SHA = '4c57d91e7b8b23558e522f8661cbe2877ef5a0116d87272cccbbb8090c829751'
TOUCH = {
    'ilitek/ylp-w00-t174bj320-b2.ili': (0x54564, 274944),
    'ilitek/ylp-w00-t174bj320.cal': (0x9ABE8, 14400),
}
ADDITIONAL = {
    'qca/brhbtnv20-ylp-w00.b34',
    'qcom/kaanapali/YLP-W00-Mic1-tplg.bin',
    'qcom/kaanapali/YLP-W00-Mic1-dp-tplg.bin',
    'regulatory.db', 'regulatory.db.p7s',
}
LIMIT = 16 * 1024 * 1024


def require(ok, msg):
    if not ok:
        raise ValueError(msg)


def read_pins(path, count):
    rows = {}
    for line in path.read_text().splitlines():
        m = re.fullmatch(r'([0-9a-f]{64})  ([A-Za-z0-9_./+-]+)', line)
        require(m is not None, f'invalid checksum entry: {path.name}')
        name = m[2]
        p = PurePosixPath(name)
        require(not p.is_absolute() and '..' not in p.parts and str(p) == name
                and name not in rows, f'invalid checksum name: {name}')
        rows[name] = m[1]
    require(len(rows) == count, f'wrong manifest count: {path.name}')
    return rows


def digest(data):
    return hashlib.sha256(data).hexdigest()


def regular(path):
    path = path.absolute()
    require(path == path.resolve(), f'linked input: {path.name}')
    require(stat.S_ISREG(path.stat().st_mode), f'not an ordinary file: {path.name}')
    return path


def read_local(root, name):
    p = regular(root / name)
    require(p.is_relative_to(root), 'source escaped its root')
    require(0 < p.stat().st_size <= LIMIT, f'file-size limit: {name}')
    return p.read_bytes()


def read_stock(src, group, name):
    if src.is_dir():
        return read_local(src, name)
    regular(src)
    if group == 'bluetooth':
        tool = shutil.which('7zz') or shutil.which('7z')
        require(tool is not None, 'install 7-Zip or supply an extracted Bluetooth tree')
        command = [tool, 'x', '-so', str(src), name]
    else:
        tool = shutil.which('dump.erofs')
        require(tool is not None, 'install erofs-utils or supply an extracted EROFS tree')
        command = [tool, '--cat', '--path=/' + name, str(src)]
    # One fixed, manifest-selected file at a time; no wildcard extraction.
    with tempfile.TemporaryFile() as tmp:
        r = subprocess.run(command, stdin=subprocess.DEVNULL, stdout=tmp,
                           stderr=subprocess.DEVNULL, timeout=90)
        require(r.returncode == 0, f'cannot extract {group}/{name}')
        length = tmp.tell()
        require(0 < length <= LIMIT, f'wrong extracted size: {group}/{name}')
        tmp.seek(0)
        return tmp.read()


def plans():
    builtin = read_pins(REPO / 'kernel/daily-firmware.sha256', 5)
    early = read_pins(HERE / 'sp4-early.sha256', 67)
    expected = {s.removeprefix('ylp/firmware/') for s in
                (REPO / 'stage1/inputs.list').read_text().splitlines()
                if s.startswith('ylp/firmware/')}
    require(set(early) | ADDITIONAL == expected and not set(early) & ADDITIONAL,
            'early manifest no longer matches the selected public revision')
    for target, pin in sorted(builtin.items()):
        yield ('vendor', 'firmware/' + Path(target).name, 'seed/firmware/' + target, pin, None)
    for target, pin in sorted(early.items()):
        if target in TOUCH:
            group, name = 'vendor', HAL
        elif target.startswith('ath12k/'):
            group, name = 'modem', 'image/peach/' + Path(target).name
        elif target.startswith('qca/brh'):
            group, name = 'bluetooth', 'image/' + Path(target).name
        elif target == 'qca/tmel_peach_20.elf' or target.startswith('qcom/kaanapali/ylp/adsp'):
            group, name = 'modem', 'image/' + Path(target).name
        else:
            raise ValueError(f'unknown stock mapping: {target}')
        yield group, name, 'stage1/ylp/firmware/' + target, pin, TOUCH.get(target)


def build(inputs, out):
    out = out.absolute()
    require(out == out.resolve() and not out.exists(), 'choose a new non-linked output')
    require(not out.is_relative_to(REPO), 'output must be outside the repository')
    require(out.parent.is_dir() and out.parent.resolve() == out.parent, 'use an existing output parent')
    for path in inputs.values():
        require(path == path.resolve() and (path.is_dir() or stat.S_ISREG(path.stat().st_mode)),
                'use existing ordinary images or extracted directories')
        require(not out.is_relative_to(path), 'output must be separate from inputs')
    with tempfile.TemporaryDirectory(prefix='.stock-', dir=out.parent) as td:
        work = Path(td) / 'files'
        work.mkdir(mode=0o700)
        receipt = []
        hal = None
        for group, name, target, pin, slice_range in plans():
            if slice_range:
                if hal is None:
                    hal = read_stock(inputs[group], group, name)
                    require(len(hal) == 665832 and digest(hal) == HAL_SHA, 'wrong SP4 touch HAL')
                off, length = slice_range
                data = hal[off:off + length]
            else:
                data = read_stock(inputs[group], group, name)
            require(digest(data) == pin, f'SP4 input hash mismatch: {group}/{name} -> {target}')
            dst = work / target
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(data)
            receipt.append(dict(source=f'{group}/{name}', target=target,
                                size=len(data), sha256=pin, slice=slice_range))
        require(len(receipt) == 72, 'unexpected extracted file count')
        report = {'stock_revision': 'MagicOS 11.0.0.117 SP4, YLP-W00 VB',
                  'extracted': receipt,
                  'missing_early': sorted('stage1/ylp/firmware/' + n for n in ADDITIONAL),
                  'complete_daily_inputs': False}
        (work / 'source-map.json').write_text(json.dumps(report, indent=2) + '\n')
        (work / 'SHA256SUMS').write_text(''.join(
            f'{item["sha256"]}  {item["target"]}\n' for item in sorted(receipt, key=lambda z: z['target'])))
        require(not out.exists(), 'output appeared during extraction')
        work.rename(out)
    return report


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--list', action='store_true', help='list stock source/target mapping; no input needed')
    for name in ('modem', 'vendor', 'bluetooth'):
        p.add_argument('--' + name, type=Path, help='extracted filesystem tree or ordinary backup image')
    p.add_argument('--out', type=Path, help='new output directory outside Git')
    args = p.parse_args()
    if args.list:
        for group, name, target, pin, span in plans():
            print(f'{group}/{name} -> {target}  {pin}' + (f'  slice {span}' if span else ''))
        return
    if not all((args.modem, args.vendor, args.bluetooth, args.out)):
        p.error('supply --modem --vendor --bluetooth --out')
    os.umask(0o077)
    try:
        report = build({n: getattr(args, n).absolute() for n in ('modem', 'vendor', 'bluetooth')}, args.out)
    except (ValueError, OSError, subprocess.SubprocessError) as e:
        p.exit(1, f'{e}\n')
    print(f'Extracted and verified {len(report["extracted"])} files. '
          f'{len(report["missing_early"])} separately supplied early inputs remain; not a daily image.')


if __name__ == '__main__':
    main()
