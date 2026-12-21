#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
root=$(cd "$(dirname "$0")" && pwd)
if [[ $# != 2 ]]; then
    echo "usage: $0 UBOOT_GIT NEW_SOURCE_DIR" >&2
    exit 2
fi
base=$(cat "$root/upstream")
git -C "$1" cat-file -e "$base^{commit}"
mkdir -- "$2"
git -C "$1" archive "$base" | tar -xf - -C "$2"
cd "$2"
while IFS= read -r patch; do
    git apply --whitespace=error "$root/patches/$patch"
done < "$root/series"
cp "$root/configs/ylp_w00_defconfig" configs/
sha256sum --strict --quiet -c "$root/files.sha256"
echo 'Verified U-Boot sources and YLP-W00 defconfig'
