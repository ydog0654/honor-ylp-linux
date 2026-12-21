# SPDX-License-Identifier: GPL-2.0-only
"""Separate mock T174 registration and optional refresh requests."""
import errno
import os
from pathlib import Path
import runpy
import select
import tempfile
from unittest.mock import patch

assert __debug__
nix = Path(__file__).resolve().parents[1]/'readiness'
touch = runpy.run_path(str(nix/'touch-ready.py'))
refresh = runpy.run_path(str(nix/'ylp-refresh.py'))['offer']


def expect(error, call):
    try:
        call()
    except error:
        return
    raise AssertionError('missing expected failure')


def simulate(root):
    gate = root/'sys/class/drm/card2/device/ylp_allow_165hz'
    gate.parent.mkdir(parents=True)
    assert refresh(root) == 'not published'
    gate.write_text('1')
    assert refresh(root) == 'already offered' and gate.read_text() == '1'
    gate.write_text('0')
    assert refresh(root) == 'offered' and gate.read_text() == '1\n'
    gate.write_text('0')
    with patch.object(Path, 'write_text', side_effect=OSError(errno.EBUSY, 'off')):
        assert refresh(root).startswith('not offered')
    with patch.object(Path, 'write_text', side_effect=OSError(errno.EIO, 'failed')):
        expect(OSError, lambda: refresh(root))
    with patch.object(Path, 'write_text', return_value=2):
        expect(RuntimeError, lambda: refresh(root))
    gate.write_text('7')
    expect(RuntimeError, lambda: refresh(root))
    gate2 = root/'sys/class/drm/card7/device/ylp_allow_165hz'
    gate2.parent.mkdir(parents=True)
    gate2.write_text('0')
    expect(RuntimeError, lambda: refresh(root))
    print('optional refresh absent, enabled, offer, off, write, readback, invalid, ambiguous')

    spi = root/'sys/bus/spi/devices/spi3.0'
    spi.mkdir(parents=True)
    (spi/'of_node').symlink_to(root/touch['NODE'])
    state = spi/'rearm_status'
    wait = touch['ready']
    expect(RuntimeError, lambda: wait(root))
    (spi/'driver').symlink_to(root/'sys/bus/spi/drivers'/touch['DRIVER'])
    expect(FileNotFoundError, lambda: wait(root))
    good = 'resumes=0 pending=0 streaming=1 suspended=0 stopped=0 fault=0'
    state.write_text(good)
    expect(RuntimeError, lambda: wait(root))
    name = spi/'input/input8/name'
    name.parent.mkdir(parents=True)
    name.write_text(touch['NAME'])
    assert wait(root) == good
    with patch.object(os.path, 'samestat', return_value=False):
        expect(RuntimeError, lambda: wait(root))
    for key in ['fault', 'stopped']:
        state.write_text(good.replace(key+'=0', key+'=1'))
        expect(RuntimeError, lambda: wait(root))

    class Events:
        def register(self, f, mask):
            assert f.name == str(state) and mask == select.POLLPRI

        def poll(self):
            state.write_text(next(self.steps))

    idle = good.replace('streaming=1', 'streaming=0')
    state.write_text(idle)
    Events.steps = iter([idle.replace('pending=0', 'pending=1'),
                         good.replace('suspended=0', 'suspended=1'), good])
    assert wait(root, Events) == good
    state.write_text(idle)
    Events.steps = iter([idle.replace('fault=0', 'fault=-5')])
    expect(RuntimeError, lambda: wait(root, Events))


with tempfile.TemporaryDirectory() as tmp:
    simulate(Path(tmp).resolve())
print('PASS touch, first stream, stale registration, stop and fault')
