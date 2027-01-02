#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Locate candidate complete stock playback intervals; no trace content output."""
import re
import sys
from pathlib import Path

PATTERN = (rb'\[\s*([0-9]+)\.(\d{6})\]\[[^\n]{1,63}?\d+:(low_latency_out|POSIX timer 0)\]'
           rb'(?:\[[^\]\n]+\]\[sipa_[^\]\n]+\] )?((?:sipa_|sia91xx_|adsp_sleepmon: Audio)[^\r\n\x00]{1,170})')

def ranges(raw):
    records = list(re.finditer(PATTERN, raw))
    for i, r in enumerate(records):
        if r[4].strip() != b'sipa_mute_get: ucontrol = 0x1, channle = 0':
            continue
        group = records[i:i+166]
        if len(group) != 166 or group[-1][4].strip() != b'sipa_mute_set: ucontrol = 1, channel_num = 0':
            continue
        stamps = [int(x[1])*1000000+int(x[2]) for x in group]
        if stamps != sorted(stamps):
            continue
        yield r.start(), group[-1].end()

if __name__ == '__main__':
    for a,b in ranges(Path(sys.argv[1]).read_bytes()):
        print(a,b)
