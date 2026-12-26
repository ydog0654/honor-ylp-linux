# SPDX-License-Identifier: MIT
"""Offline ALSA control, session manager and PCM fixtures. No live devices."""
from argparse import Namespace
import importlib.util
from pathlib import Path
import struct
import sys
import tempfile
from unittest.mock import patch


def load(path):
    spec = importlib.util.spec_from_file_location("tested", path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


c, a = map(load, sys.argv[1:])
rules = dict(c.controls())
assert len(rules) == 28
for dec, (amic, adc, swr) in enumerate(((3, 4, 9), (1, 1, 4), (5, 2, 5)), 1):
    assert rules[f'ADC{adc} MUX'] == f'CH{adc}_AMIC{amic}'
    assert rules[f'TX SMIC MUX{dec}'] == f'SWR_MIC{swr}'
    assert rules[f'TX_DEC{dec} Volume'] == '84' and rules[f'ADC{adc} Volume'] == '12'
    assert rules[f'TX{adc-1} MODE'] == 'ADC_LP'
assert list(rules)[-1] == c.MIXER

# Per-session values may differ from register defaults.
original = {k: 'off' if v == 'on' else '8' if v == '12' else '0' for k, v in rules.items()}
current = original.copy()
old = 'HiFi'
writes = []
fail = None


def command(*args):
    global old
    if args[0] == 'pactl':
        if args[1] == 'set-card-profile':
            assert args[2] == 'capture'
            old = args[3]
            if fail == 'profile' and old == 'off':
                raise TimeoutError("mock timeout after applying profile")
            return
        return c.json.dumps([dict(name='capture', active_profile=old, properties={'alsa.id': c.CARD}),
                             dict(name='speakers', properties={'alsa.id': 'YLPSpk40'})])
    assert args[0] == 'amixer' and args[args.index('-c')+1] == c.CARD and old == 'off'
    name = next(arg[6:-1] for arg in args if arg.startswith("name='"))
    if 'cget' in args:
        item = '' if rules[name] in ('12', '84', 'on') else f"; Item #4 '{rules[name]}'\n"
        suffix = ',off' if name == c.MIXER else ''
        return f"  {item}  : values={current[name]}{suffix}\n"
    assert 'cset' in args
    writes.append(name)
    current[name] = args[-1]
    if len(writes) == fail:
        raise OSError("mock cset failed after write")


with tempfile.TemporaryDirectory() as tmp, patch.object(c, "command", command):
    c.PCM = root = Path(tmp) / "pcm2c/sub0"
    root.mkdir(parents=True)
    status = root/'status'
    status.write_text('closed\n')
    with patch.object(c, "command", return_value="  : values=on,on\n"):
        try:
            c.get(c.MIXER)
        except RuntimeError:
            pass
        else:
            raise AssertionError("unexpected second slot")
    dp = Path(tmp) / "pcm4p/sub0/status"
    dp.parent.mkdir(parents=True)
    dp.write_text("state: RUNNING\n")
    try:
        with c.route(False):
            raise AssertionError("busy MM5 was disconnected")
    except RuntimeError as exc:
        assert "MM5" in str(exc) and old == "HiFi" and not writes
    dp.write_text("closed\n")
    c.closed()
    dp.unlink()
    for fail in (None, 13):
        writes.clear()
        try:
            with c.route(False):
                assert not fail and old == "off"
                assert all(current[k] == (v if v in ("12", "84", "on") else "4")
                           for k, v in rules.items())
        except OSError:
            assert fail
        assert old == "HiFi" and current == original
        n = fail or len(rules)
        assert writes == list(rules)[:n] + list(reversed(list(rules)[:n]))
    fail = 'profile'
    writes.clear()
    try:
        with c.route(False):
            assert False
    except TimeoutError:
        assert not writes and old == 'HiFi'
    fail = None
    try:
        with c.route(False):
            old = "HiFi"  # The session manager took ownership.
    except RuntimeError as exc:
        assert "profile" in str(exc) and writes == list(rules)
    else:
        raise AssertionError("unowned mixer was changed")
    current.update(original)
    status.write_text("state: RUNNING")
    writes.clear()
    try:
        with c.route(False):
            assert False
    except RuntimeError:
        assert not writes and old == "HiFi"
    for mode, count in (("record", 1), ("raw", 2), ("voice", 3)):
        cmds = c.pipeline(Namespace(mode=mode, seconds=3, cal=None))
        assert len(cmds) == count and cmds[0][3] == "hw:YLPW00Mic1,2"
        assert "--fatal-errors" in cmds[0] and "--period-size=1920" in cmds[0]
        assert not any('YLPSpk' in x for cmd in cmds for x in cmd)
    # Only spawn private fixture producers. No hardware or session manager.
    (root/'hw_params').write_text("\n".join(c.HARDWARE))
    opts = Namespace(mode="record", seconds=1)
    for n, rc in ((288000, 0), (120, 0), (288000, 7)):
        out = root/f'run-{n}-{rc}'
        producer = [sys.executable, '-c', 'import sys, time; time.sleep(.12); '
                    f'sys.stdout.buffer.write(bytes({n})); sys.exit({rc})']
        with patch.object(c, 'pipeline', return_value=[producer]):
            try:
                with c.recording(out) as f:
                    c.capture(opts, f)
            except RuntimeError as exc:
                assert ('short' if not rc else 'pipeline failed') in str(exc)
        assert out.exists() == (rc == 0 and n == 288000)
        assert out.with_suffix('.partial').exists() != out.exists()
    raw = root/'test.s16'
    raw.write_bytes(struct.pack("<3h", 10, -20, 30) * 48000)
    result = a.analyze(raw, root/'slots')
    assert not result["identical_pairs"] and result["peak"] == [10, 20, 30]
    for i, v in enumerate((10, -20, 30)):
        assert (root/f'slots/slot{i}.s16').read_bytes() == struct.pack('<h', v)*48000
    raw.write_bytes(bytes(6 * 48000))
    assert len(a.analyze(raw)['identical_pairs']) == 3
print("PASS MM3 route, capture isolation, reverse unwind, gain restore, raw slots")
