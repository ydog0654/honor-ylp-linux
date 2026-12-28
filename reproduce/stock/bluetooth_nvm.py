#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Apply only the verified factory SP4 W00 RF overlay to the original NVM.
No new RF values, arbitrary board files, address changes or device writes.
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import stat
import struct

BASE_SHA = 'b3db3054372fbe9d21162bbf2feb2afe400b883e4b1e38eb91d608fa90a41bd6'
RF_SHA = '519eea9e9a908eef1879fb8645f632aa861ed95203683168870cc10ebbfebf84'
RESULT_SHA = '72aeb10b3d949b1c66e570514350ea375131c874387b88a218712f0f19825335'


def require(ok, what):
    if not ok:
        raise ValueError(what)


def sha(b):
    return hashlib.sha256(b).hexdigest()


def read(path, size, expected):
    p = path.absolute()
    require(p == p.resolve() and stat.S_ISREG(p.stat().st_mode)
            and p.stat().st_size == size, 'wrong or linked stock file')
    data = p.read_bytes()
    require(len(data) == size and sha(data) == expected, 'wrong SP4 stock file hash')
    return data


def overlay(nvm, rf):
    require(nvm[0] == 2 and int.from_bytes(nvm[1:4], 'little') == len(nvm)-4,
            'NVM envelope')
    tags = {}
    pos = 4
    while pos < len(nvm):
        require(pos + 12 <= len(nvm), 'truncated tag')
        tag, size = struct.unpack_from('<HH', nvm, pos)
        pos += 12
        require(pos + size <= len(nvm) and tag not in tags, 'NVM boundaries')
        tags[tag] = pos, size
        pos += size
    require(len(tags) == 106 and tags.get(17, (0,0))[1] == 6
            and nvm[tags[17][0]+1] == 0x11, 'Brahma NVM or baud mismatch')
    data = bytearray(nvm)
    rows = rf.decode('ascii').splitlines()
    seen = set()
    counts = {35: 0, 36: 0, 87: 0, 217: 0}
    for i in range(0, len(rows), 3):
        row = re.fullmatch(r'Tag([0-9]+) Offset([0-9]+) Value([0-9a-fA-F]{2})',
                           ' '.join(rows[i:i+3]))
        require(row is not None, 'invalid factory RF triple')
        tag, index = int(row[1]), int(row[2])
        require(tag in counts and tag in tags and (tag,index) not in seen,
                'unexpected or repeated RF target')
        start, length = tags[tag]
        require(index < min(length,256), 'RF offset outside NVM')
        data[start+index] = int(row[3], 16)
        seen.add((tag,index))
        counts[tag] += 1
    require(counts == {35: 5, 36: 8, 87: 160, 217: 61}, 'RF overlay incomplete')
    return bytes(data)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--nvm', type=Path, required=True)
    p.add_argument('--rf', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    a = p.parse_args()
    try:
        repo = Path(__file__).resolve().parents[2]
        out = a.out.absolute()
        require(not out.exists() and out == out.resolve() and out.parent.is_dir()
                and not out.is_relative_to(repo), 'choose a new output outside Git')
        result = overlay(read(a.nvm,14049,BASE_SHA), read(a.rf,6195,RF_SHA))
        require(len(result) == 14049 and sha(result) == RESULT_SHA, 'generated NVM mismatch')
        with os.fdopen(os.open(out,os.O_WRONLY|os.O_CREAT|os.O_EXCL|os.O_NOFOLLOW,0o600),'wb') as f:
            f.write(result)
        require(out.read_bytes() == result, 'readback mismatch')
        print('Verified W00 factory overlay: 234 records, 14049 bytes; output SHA-256 matches driver input.')
    except (ValueError, OSError, UnicodeError, struct.error) as e:
        p.exit(1, f'{e}\n')


if __name__ == '__main__':
    main()
