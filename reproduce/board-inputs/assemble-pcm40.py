#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Verify all v0.1.2 PCM40 base inputs before copying to a private output tree."""
import argparse
import hashlib
import os
from pathlib import Path

root = Path(__file__).resolve().parent
repo = root.parents[1]
manifest = repo / "kernel/pcm40/base.sha256"
private = {"banks.inc", "graph.inc", "path.inc", "spr.inc", "nominal.h"}
ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument("--check-public", action="store_true")
ap.add_argument("local_inputs", nargs="?", type=Path)
ap.add_argument("output", nargs="?", type=Path)
a = ap.parse_args()
if not a.check_public and (a.local_inputs is None or a.output is None):
    ap.error("provide private local_inputs and new output directory")
if a.check_public and (a.local_inputs or a.output):
    ap.error("--check-public takes no paths")
items = {}
for row in manifest.read_text().splitlines():
    digest, name = row.split()
    if Path(name).name != name or name in items:
        raise SystemExit("invalid manifest")
    if name in private and a.check_public:
        continue
    file = (a.local_inputs if name in private else root / "pcm40-source") / name
    if file.is_symlink() or not file.is_file():
        raise SystemExit(f"missing regular input: {name}")
    content = file.read_bytes()
    if hashlib.sha256(content).hexdigest() != digest:
        raise SystemExit(f"{name}: release digest mismatch; do not use another unit's calibration or override checks")
    items[name] = content
if len(items) != (18 if a.check_public else 23):
    raise SystemExit("incomplete manifest")
if not a.check_public:
    if any(p.resolve().is_relative_to(repo) for p in (a.output, a.local_inputs)):
        raise SystemExit("private input and output directories must be outside checkout")
    os.umask(0o077)
    a.output.mkdir(mode=0o700, parents=False, exist_ok=False)
    for name, content in items.items():
        with (a.output / name).open("xb") as f:
            f.write(content)
print(f"PASS {len(items)} exact base source digests")
