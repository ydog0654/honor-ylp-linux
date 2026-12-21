#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Compile only the prepared read function against an in-memory block device.
set -euo pipefail
root=$(cd "$(dirname "$0")" && pwd)
test "$#" = 1 || { echo "usage: $0 SOURCE" >&2; exit 2; }
tmp=$(mktemp -d)
trap 'rm -f "$tmp/fs_devread.inc" "$tmp/test"; rmdir "$tmp"' EXIT
awk '/^int fs_devread\(/ { copy = 1 } copy { print } copy && /^}/ { exit }' \
    "$1/fs/fs_internal.c" > "$tmp/fs_devread.inc"
gcc -std=gnu11 -O2 -Wall -Wextra -Werror -I"$tmp" "$root/read-test.c" -o "$tmp/test"
"$tmp/test"
