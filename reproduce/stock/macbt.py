#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Prepare the same owner's signed OEM MACBT record from an offline backup.
The OEM signature and running device's CID still have to pass the unmodified
kernel driver. This does not generate addresses, sign records or modify OEMINFO.
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import stat
import struct
import sys

API_SHA = 'f280973a5dbff17cd655e71efa3b32a59b5af016eabd5919f8a89eebda791771'
KEY_SHA = 'c36963f2168d9a57b2056fcbcd0608fadfe2a85dee62fccb4240a9ed94ee27e3'


def require(ok, what):
    if not ok:
        raise ValueError(what)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def read_file(path, size=None, maximum=None):
    p = path.absolute()
    require(p == p.resolve(), 'input must be an ordinary unlinked backup file')
    st = p.stat()
    require(stat.S_ISREG(st.st_mode), 'not an ordinary backup file')
    if size is not None:
        require(st.st_size == size, 'wrong OEMINFO size')
    if maximum is not None:
        require(0 < st.st_size <= maximum, 'wrong API size')
    b = p.read_bytes()
    require(len(b) == st.st_size, 'input size changed')
    return b


def extract(data, api):
    require(len(data) == 96 << 20 and sha(api) == API_SHA, 'wrong SP4 OEMINFO/API profile')
    offsets = [i for i in range(0, len(data), 4096)
               if data[i:i+8] == b'OEM_INFO' and struct.unpack_from('<I',data,i+12)[0] == 1512]
    require(offsets == [0x80b000], 'stock MACBT record layout mismatch')
    off = offsets[0]
    require(struct.unpack_from('<5I',data,off+8) == (8,1512,1,415,1), 'MACBT header mismatch')
    require(struct.unpack_from('<5I',data,off+4104)[:4] == (8,1513,1,415), 'WLAN neighbour mismatch')
    r = data[off+512:off+927]
    require(re.fullmatch(b'[A-F0-9]{12}', r[:12]) and r[396:399] == b'16\0', 'MACBT format mismatch')
    require(r[:12] != data[off+4608:off+4620] and int(r[:12],16)
            and not int(r[:2],16) & 3, 'not a distinct factory public address')
    require(struct.unpack_from('<QQIIIIII',api,0x10098) ==
            (0x2f6a,0x2ac1,384,12,1,51,0xffffffff,0), 'factory API profile mismatch')
    require(api[0x2f6a:].startswith(b'MACBT\0') and api[0x2ac1:].startswith(b'RSA3072_SHA256_PSS\0')
            and api[0x3ee0:].startswith(b'0XEED6000024\0'), 'factory profile strings mismatch')
    require(struct.unpack_from('<Q',api,0x14430)[0] == 0x4778, 'public key reference mismatch')
    pub = api[0x477c:0x477c+398]
    require(sha(pub) == KEY_SHA and pub[-5:] == bytes.fromhex('0203010001'), 'OEM public key mismatch')
    n = int.from_bytes(pub[9:393], 'big')
    s = int.from_bytes(r[12:396], 'big')
    require(0 < s < n and n.bit_length() == 3072, 'signature envelope range')
    em = pow(s,65537,n).to_bytes(384,'big')
    h = em[351:383]
    mask = b''.join(hashlib.sha256(h+struct.pack('>I',i)).digest() for i in range(11))
    db = bytearray(x ^ y for x,y in zip(em[:351],mask))
    db[0] &= 127
    require(em[383] == 188 and not em[0] & 128 and db[:319] == bytes(318)+b'\1', 'signature envelope profile')
    # Final signed hash uses the current unit's CID and is checked by the original driver.
    require(len(r + pub) == 813, 'record size')
    return r + pub


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--oeminfo', type=Path, required=True)
    cli.add_argument('--oeminfo-sha256', required=True, help='independently retained checksum of this owner backup')
    cli.add_argument('--vendor-api', type=Path, required=True)
    cli.add_argument('--out', type=Path, required=True, help='new private directory outside Git')
    a = cli.parse_args()
    try:
        repo = Path(__file__).resolve().parents[2]
        out = a.out.absolute()
        require(not out.exists() and out == out.resolve() and out.parent.is_dir()
                and not out.is_relative_to(repo), 'choose a new private output directory outside repository')
        require(re.fullmatch('[0-9a-f]{64}', a.oeminfo_sha256), 'invalid archived OEMINFO hash')
        data = read_file(a.oeminfo, size=96 << 20)
        require(sha(data) == a.oeminfo_sha256, 'owner backup hash mismatch')
        record = extract(data, read_file(a.vendor_api, maximum=16 << 20))
        os.umask(0o077)
        out.mkdir(mode=0o700)
        (out/'ylp-macbt.bin').write_bytes(record)
        (out/'SHA256SUMS').write_text(sha(record)+'  ylp-macbt.bin\n')
        require((out/'ylp-macbt.bin').read_bytes() == record, 'private output readback')
        print('Local 813-byte signed record prepared. Actual device CID and signature acceptance still required.')
    except (ValueError, OSError, struct.error) as e:
        cli.exit(1, f'{e}\n')


if __name__ == '__main__':
    main()
