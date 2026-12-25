# SPDX-License-Identifier: GPL-2.0-only
"""Small regression for the actual service policy and development protocol."""
import runpy
from pathlib import Path

api = runpy.run_path(str(Path(__file__).resolve().parents[1] / "desktop/ylp-cabl.py"))
Frame, Policy = api["Frame"], api["Policy"]
half, cmd = api["HALF"], api["COMMAND"]
assert api["SAMPLE"].size == 1064 and cmd.size == 536
assert api["minimum"](496, 716) == 1024
assert 820 < api["minimum"](614, 716) < 840
for mode, floor in api["FLOORS"].items():
    p = Policy(mode)
    f = Frame(1, 120, (half, half), [2 * half] + [0] * 255, 1638, 1638, 1024, 0)
    for _ in range(32):
        packet, again = p.step(f)
        if not packet:
            break
        _, version, request, scale, limit, *lut = cmd.unpack(packet)
        assert version == 1 and request == 1638 and limit == floor
        assert floor <= scale < f.scale
        assert lut[0] == 0 and lut[-1] == 1023 and lut == sorted(lut)
        assert all(4*i <= y <= 5*i+1 for i, y in enumerate(lut))
        f.scale, f.vlut = scale, 1
        f.ns += 65_000_000
    assert not packet and not again and f.scale <= floor + 2
    f.bins.reverse()
    f.ns += 65_000_000
    assert cmd.unpack(p.step(f)[0])[3] > f.scale
    f.ns += 65_000_000
    f.request, f.scale = 40, 1024
    assert cmd.unpack(p.step(f)[0])[3:5] == (1024, 0)
    print(mode, "PASS dark convergence, white recovery, slider bypass")
f.pixels = (0, 2 * half)
try:
    p.step(f)
except ValueError:
    print("PASS unbalanced histogram rejected")
else:
    raise AssertionError("unpaired frame")
