# SPDX-License-Identifier: GPL-2.0-only
"""Offer the optional mode once. The kernel owns the 120 Hz precondition."""
import errno
from pathlib import Path


def offer(root):
    attrs = list((root/'sys/class/drm').glob('card[0-9]*/device/ylp_allow_165hz'))
    if not attrs:
        return 'not published'
    if len(attrs) != 1:
        raise RuntimeError('ambiguous YLP display')
    gate, = attrs
    value = gate.read_text().strip()
    if value == '1':
        return 'already offered'
    if value != '0':
        raise RuntimeError('invalid refresh state')
    try:
        gate.write_text('1\n')
    except OSError as error:
        if error.errno == errno.EBUSY:
            return 'not offered, active 120 Hz panel required'
        raise
    if gate.read_text().strip() != '1':
        raise RuntimeError('optional refresh mode was not accepted')
    return 'offered'


if __name__ == '__main__':
    print('YLP 165 Hz', offer(Path('/')))
