#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Rebuild the project-specific v0.1.2 daily Linux base DTB from local source only.
set -euo pipefail
export LC_ALL=C
umask 077
test "$#" = 1 || { echo "usage: $0 NEW-BASE.dtb" >&2; exit 2; }
root=$(cd "$(dirname "$0")" && pwd)
t="$root/dt-source"
p="$t/tree/p"
k="$t/tree/k"
output=$(realpath -m "$1")
test ! -e "$output" && test ! -L "$output" && test -d "$(dirname "$output")"
(cd "$t" && sha256sum --strict --quiet -c SOURCE.sha256)
d=$(mktemp -d "$(dirname "$output")/.ylp-dt.XXXXXXXX")
trap 'rm -rf "$d"' EXIT
compile() {
    "${TARGET_CLANG:-clang}" -E -nostdinc -undef -D__DTS__ -x assembler-with-cpp -I "$p/nixos/phase1" \
        -I "$k/arch/arm64/boot/dts/qcom" -I "$k/include" "$1" -o "$2.pp"
    dtc -q -I dts -O dtb -o "$2" "$2.pp"
}
expect() {
    printf '%s  %s\n' "$1" "$2" | sha256sum --strict --quiet -c -
}
compile "$p/nixos/phase1/lockmerge/board.dts" "$d/lock.dtb"
expect 8018b558dea7d7c443905acd7df66212c19dbc7295475f5f8b87caba1fe3bff3 "$d/lock.dtb"
sed '1s|"board.dts"|"lockmerge/board.dts"|' "$t/joint.dts" > "$d/joint.dts"
compile "$d/joint.dts" "$d/mic.dtb"
tlmm=$(fdtget -tx "$d/mic.dtb" /soc@0/pinctrl@f100000 phandle)
sed "s/<0x50 17/<0x$tlmm 17/g" "$t/va.dtso" > "$d/va.dtso"
for name in idle buses; do dtc -q -I dts -O dtb -o "$d/$name.dtbo" "$t/$name.dtso"; done
dtc -q -I dts -O dtb -o "$d/va.dtbo" "$d/va.dtso"
fdtoverlay -i "$d/mic.dtb" -o "$d/early.dtb" "$d"/{idle,buses,va}.dtbo
expect b3729ee2c29b866627222bdcaf2059ce342d4d6401dada8cb5b3dabc6f370fb9 "$d/early.dtb"
python3 -IB "$t/check_dt.py" "$d/early.dtb"
dtc -q -I dtb -O dts -o "$d/early.dts" "$d/early.dtb"
expect c49ab5f40459646749895b116b08b3689411f25aa10e2c8a0425acb4443b947a "$d/early.dts"
patch --batch --forward --fuzz=0 "$d/early.dts" -o "$d/daily-base.dts" < "$t/daily-base.patch"
expect be11e0e899a20ef39188a9a619342ce3bb8f2374b0f79210376d8ecd2760d99d "$d/daily-base.dts"
dtc -q -I dts -O dtb -o "$d/compiled.dtb" "$d/daily-base.dts"
python3 -IB "$t/repack-string-table.py" "$d/compiled.dtb" "$t/property-order.txt" "$d/repacked.dtb"
python3 -IB "$t/check_dt.py" "$d/repacked.dtb"
dtc -qq -I dtb -O dts -o "$d/readback.dts" "$d/repacked.dtb"
cmp "$d/daily-base.dts" "$d/readback.dts"
expect 000d922076124a3be4154b477db95f01588e596eedcc6d535c186121ac9f33ce "$d/repacked.dtb"
# Avoid symlink/missing output races; this entry only publishes an ordinary new file.
python3 - "$d/repacked.dtb" "$output" <<'PY'
from pathlib import Path
import sys
a, b = map(Path, sys.argv[1:])
with b.open("xb") as f:
    f.write(a.read_bytes())
PY
sha256sum "$output"
