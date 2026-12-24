#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Stage a private kmod tree for stage 2, separate from the fixed radio initramfs.
set -euo pipefail
export LANG=C.UTF-8 LC_ALL=C.UTF-8
obj=$(realpath "$1")
dest=$(realpath -m "$2")
cd "$obj"
release=$(cat include/config/kernel.release)
for name in nfs nfsv3 nfsv4 cifs; do
    grep -q "/$name\.o$" modules.order
done
mkdir "$dest"
dir="$dest/lib/modules/$release"
mkdir -p "$dir/kernel"
cp modules.builtin modules.builtin.modinfo "$dir/"
sed 's|^|kernel/|;s|\.o$|.ko|' modules.order > "$dir/modules.order"
while read -r path; do
    mod=${path#kernel/}
    [[ $(modinfo -F vermagic "$mod") == "$release "* ]]
    install -Dm644 "$mod" "$dir/$path"
done < "$dir/modules.order"
llvm-objcopy -O binary --only-section=.notes vmlinux "$dest/notes.bin"
test -s "$dest/notes.bin"
depmod -b "$dest" -F System.map -e "$release"
for name in nfsv3 nfsv4 cifs; do
    modprobe -C /dev/null -d "$dest" -S "$release" --show-depends "$name"
done
(cd "$dest"; find lib -type f -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS
 sha256sum notes.bin >> SHA256SUMS)
