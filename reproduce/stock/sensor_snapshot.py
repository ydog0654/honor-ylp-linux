#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Pack the owner's already extracted Sensors PD inputs into a local YLPSPD3 snapshot."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import stat
import struct

CFG = '/vendor/etc/sensors/'
REG = '/mnt/vendor/persist/sensors/registry/'
PRODUCT = '/proc/device-tree/honor_sensor_info/product_name'
MAX_TOTAL = 8 << 20
MAX_FILE = 65536


def require(ok, why):
    if not ok:
        raise ValueError(why)


def inputs(root, prefix):
    root = root.absolute()
    require(root == root.resolve() and root.is_dir(), f'expected extracted directory: {prefix}')
    for p in sorted(root.rglob('*')):
        require(not p.is_symlink(), f'linked entry in {prefix}')
        if p.is_dir():
            continue
        name = prefix + p.relative_to(root).as_posix()
        yield name, p


def encode(paths):
    names, records, total = set(), [], 12
    for name, p in paths:
        require(re.fullmatch(r'/[A-Za-z0-9_./+-]+', name) and '..' not in name
                and '/./' not in name and not name.endswith('/.'), 'invalid registry path')
        require(name not in names, 'duplicate registry path')
        require(p.absolute() == p.resolve(), 'linked input')
        st = p.stat()
        require(stat.S_ISREG(st.st_mode) and 0 <= int(st.st_mtime) <= 0xffffffff,
                'expected ordinary source and valid mtime')
        n = name.encode('ascii')
        require(len(n) < 256 and 0 < st.st_size <= MAX_FILE, f'unsupported entry size: {name}')
        data = p.read_bytes()
        require(len(data) == st.st_size, 'source changed during read')
        if name == PRODUCT:
            require(data == b'YLP\0', 'expected target board product YLP')
        names.add(name)
        record = struct.pack('<III', len(n), len(data), int(st.st_mtime)) + n + data
        total += len(record)
        require(total <= MAX_TOTAL and len(names) <= 512, 'snapshot too large')
        records.append(record)
    required = {PRODUCT, CFG+'sns_reg_config', CFG+'config/json.lst', REG+'parsed_file_list.csv'}
    require(required <= names, 'snapshot missing required owner data')
    return b'YLPSPD3\0' + struct.pack('<I', len(records)) + b''.join(records)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vendor-sensors', type=Path, required=True)
    parser.add_argument('--persist-registry', type=Path, required=True)
    parser.add_argument('--product-name', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    a = parser.parse_args()
    try:
        repo = Path(__file__).resolve().parents[2]
        out = a.out.absolute()
        require(out == out.resolve() and not out.is_relative_to(repo)
                and out.parent.is_dir() and not out.exists(),
                'choose a new ordinary output outside the repository')
        require((a.vendor_sensors.resolve() not in out.parents
                 and a.persist_registry.resolve() not in out.parents), 'separate output from source')
        paths = [(PRODUCT, a.product_name.absolute())]
        paths.extend(inputs(a.vendor_sensors, CFG))
        paths.extend(inputs(a.persist_registry, REG))
        snap = encode(paths)
        with os.fdopen(os.open(out, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o600), 'wb') as stream:
            stream.write(snap)
        require(out.read_bytes() == snap, 'snapshot readback mismatch')
        print('Private snapshot created:', len(paths), 'entries,', len(snap), 'bytes')
        print(hashlib.sha256(snap).hexdigest())
    except (ValueError, OSError) as e:
        parser.exit(1, f'{e}\n')


if __name__ == '__main__':
    main()
