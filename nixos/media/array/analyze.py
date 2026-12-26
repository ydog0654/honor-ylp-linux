#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Inspect private interleaved PCM. This cannot identify acoustic positions."""
from array import array
import argparse
from contextlib import ExitStack
import itertools
import json
import math
import os
from pathlib import Path
import sys

LABELS = ("AMIC3", "AMIC1", "AMIC5")


def analyze(path, split=None):
    pairs = list(itertools.combinations(range(3), 2))
    peak, clipped, energy, different = ([0]*3 for _ in range(4))
    frames = steady = 0
    with ExitStack() as stack:
        f = stack.enter_context(path.open("rb"))
        if split:
            split.mkdir(mode=0o700)
            files = [stack.enter_context((split / f"slot{i}.s16").open("xb")) for i in range(3)]
        while chunk := f.read(48000 * 6):
            if len(chunk) % 6:
                raise ValueError("incomplete three-channel frame")
            samples = array("h", chunk)
            if sys.byteorder != "little":
                samples.byteswap()
            slots = [samples[i::3] for i in range(3)]
            skip = max(0, 24000 - frames)
            frames += len(slots[0])
            steady += max(0, len(slots[0]) - skip)
            for i, data in enumerate(slots):
                peak[i] = max(peak[i], max(data), -min(data))
                clipped[i] += data.count(32767) + data.count(-32768)
                stable = data[skip:]
                energy[i] += math.sumprod(stable, stable)
                if split:
                    if sys.byteorder != "little":
                        data.byteswap()
                    data.tofile(files[i])
            for i, (a, b) in enumerate(pairs):
                different[i] |= slots[a][skip:] != slots[b][skip:]
    if not steady:
        raise ValueError("need more than 0.5 seconds")
    return dict(frames=frames, stable_frames=steady, candidate_order=LABELS,
                peak=peak, full_scale_samples=clipped,
                stable_rms_dBFS=[round(10*math.log10(e/steady/32768**2), 2) if e else None
                                 for e in energy],
                identical_pairs=[pair for pair, diff in zip(pairs, different) if not diff])


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("pcm", type=Path)
    cli.add_argument("--split", type=Path, help="new private directory for the three mono files")
    args = cli.parse_args()
    os.umask(0o077)
    result = analyze(args.pcm, args.split)
    print(json.dumps(result, indent=2))
    if (result["identical_pairs"] or None in result["stable_rms_dBFS"] or
            any(result["full_scale_samples"])):
        sys.exit("check for duplicate, silent or full-scale samples")
