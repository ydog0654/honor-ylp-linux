#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Rebuild only the matching, non-device-specific control DTB as an ordinary file.
set -euo pipefail
umask 077
here=$(cd "$(dirname "$0")" && pwd)
[[ $# == 2 ]] || { echo "usage: $0 LINUX_GIT NEW_WORKSPACE" >&2; exit 2; }
[[ ! -e "$2" && ! -L "$2" ]] || { echo "workspace already exists" >&2; exit 2; }
pin=87b69755cfd30f028f8f8822a7f1ea88036f7d88
git -C "$1" cat-file -e "$pin^{commit}"
mapfile -t upstream < "$here/control/upstream-files"
[[ ${#upstream[@]} = 30 ]]
mkdir "$2"
git -C "$1" archive "$pin" -- "${upstream[@]}" | tar -xf - -C "$2"
work=$(cd "$2" && pwd)
d="$work/arch/arm64/boot/dts/qcom"
cp "$here/control/"*.dts* "$d/"
cc -E -nostdinc -I "$work/include" -undef -D__DTS__ -x assembler-with-cpp \
    -o "$work/control.dts.tmp" "$d/kaanapali-honor-ylp-w00.dts"
dtc -o "$work/control.dtb.tmp" -b 0 -i "$d" -i "$work/include" \
    -Wno-unique_unit_address -Wno-unit_address_vs_reg -Wno-avoid_unnecessary_addr_size \
    -Wno-alias_paths -Wno-interrupt_map -Wno-simple_bus_reg "$work/control.dts.tmp"
test "$(stat -c %s "$work/control.dtb.tmp")" = 115784
echo "73e334e1a4bac68b90044e064a41f1900158e8fd971e88eb90d7fa21c64c3ff8  $work/control.dtb.tmp" | sha256sum --strict --check
mv "$work/control.dtb.tmp" "$work/control.dtb"
echo "Matching control DTB: $work/control.dtb"
