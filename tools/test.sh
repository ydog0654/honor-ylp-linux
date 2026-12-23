#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Run from any directory in the pinned shell, without opening a board device.
set -euo pipefail
cd "$(dirname "$0")/.."
for test_file in pogo/tests/*.py nixos/tests/*.py; do
    printf '\nRunning %s\n' "$test_file"
    python3 -IB "$test_file"
done
printf '\nRunning nixos/usb/test.sh\n'
bash nixos/usb/test.sh
