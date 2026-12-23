# SPDX-License-Identifier: GPL-2.0-only
"""Exercise the capture and USB readiness scripts in a disposable directory."""
from pathlib import Path
import subprocess
import tempfile

assert __debug__
source = Path(__file__).resolve().parents[1] / 'readiness'
capture = Path('proc/asound/YLPW00Mic1/pcm2c/sub0/status')
pcm = Path('dev/snd/pcmC1D2c')
mic = Path('run/ylp-mic-ready')
port = Path('sys/class/udc/a600000.usb/state')
battery = Path('sys/class/power_supply/qcom-battmgr-usb')
telemetry = battery / 'device/telemetry_state'
marker = Path('run/ylp/pc-ready')


def run(root, filename, prelude='', success=True):
    script = (source / filename).read_text()
    for prefix in ('run', 'sys', 'proc', 'dev'):
        script = script.replace(f'/{prefix}/', f'./{prefix}/')
    result = subprocess.run(['bash', '-c', prelude + '\n' + script], cwd=root,
                            capture_output=True, text=True, timeout=5)
    assert (result.returncode == 0) == success, (filename, result.stderr)


def audio(root):
    for d in (pcm.parent, capture.parent, mic.parent):
        (root / d).mkdir(parents=True)
    run(root, 'mic-ready.sh', success=False)
    assert not (root / mic).exists()
    (root / pcm).touch()
    run(root, 'mic-ready.sh', f'''
    ticks=0
    sleep() {{
        test "$1" = 0.1
        ticks=$((ticks + 1))
        if test "$ticks" = 105; then touch {capture}; fi
        test "$ticks" -le 105
    }}
    ''')
    assert (root / mic).is_dir()
    run(root, 'mic-ready.sh')
    (root / mic).rmdir()
    run(root, 'mic-ready.sh')
    assert (root / mic).is_dir()


def usb(root, state, present, kind, expected):
    for d in (port.parent, telemetry.parent, marker.parent):
        (root / d).mkdir(parents=True)
    (root / port).write_text(state + '\n')
    if state != 'configured':
        (root / battery / 'online').write_text(present + '\n')
        (root / battery / 'usb_type').write_text(f'[{kind}]\n')
    for status in ('up=0 retired=0 ', 'up=1 retired=1 '):
        (root / telemetry).write_text(status + 'tx=0\n')
        run(root, 'usb-ready.sh')
        assert not (root / marker).exists()
    (root / telemetry).write_text('up=1 retired=0 tx=1\n')
    run(root, 'usb-ready.sh')
    assert (root / marker).exists() == expected, (state, present, kind)
    if expected:
        (root / marker).unlink()
        run(root, 'usb-ready.sh')
        assert not (root / marker).exists()


with tempfile.TemporaryDirectory() as tmp:
    base = Path(tmp)
    audio(base / 'audio')
    native = base / 'native'
    flag = native/'sys/bus/platform/devices/a600000.usb/of_node/usb-role-switch'
    flag.parent.mkdir(parents=True)
    flag.touch()
    (native/marker.parent).mkdir(parents=True)
    run(native, 'usb-ready.sh')
    assert (native/'run/ylp/pc-seen').is_dir() and not (native/marker).exists()
    run(native, 'usb-ready.sh')
    assert not (native/marker).exists()
    for i, case in enumerate((
        ('configured', '', '', True), ('not attached', '0', 'Unknown', True),
        ('not attached', '1', 'DCP', True), ('not attached', '1', 'C', True),
        ('not attached', '1', 'Unknown', True), ('not attached', '1', 'SDP', False),
        ('not attached', '1', 'CDP', False), ('addressed', '1', 'SDP', False),
        ('not attached', '', 'C', False),
    )):
        usb(base / str(i), *case)
print('PASS capture coldplug, disappearance, late registration and ten USB cases')
