#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Check resolved phandles, including a radio-only composition kept in temporary storage.
set -euo pipefail
test "$#" = 2 || { echo "usage: $0 SOURCE BASE_DTB" >&2; exit 2; }
src=$1
board="$src/arch/arm64/boot/dts/qcom"
tmp=$(mktemp -d)
trap 'rm -f "$tmp/radio.dts" "$tmp/radio.dtb"; rmdir "$tmp"' EXIT

expect() {
    local got
    got=$(fdtget -t "$1" "$dtb" "$2" "$3")
    if [[ $got != "$4" ]]; then
        printf '%s %s: expected %s, got %s\n' "$2" "$3" "$4" "$got" >&2
        exit 1
    fi
}

rails=/soc@0/rsc@18900000
usb=/soc@0/phy@88e3000
ufs=/soc@0/phy@1d80000
pcie=/soc@0/phy@1c06000
adc=/soc@0/arbiter@c400000/spmi@c426000/pmic@0/adc@9000
alarm=/soc@0/arbiter@c400000/spmi@c437000/pmic@7/temp-alarm@a00

check_common() {
    expect s / compatible 'honor,ylp-w00 qcom,kaanapali'
    expect s "$usb" status okay
    expect s "$ufs" status okay
    expect s /soc@0/ufs@1d84000 status okay
    expect s "$rails/regulators-6/ldo3" regulator-name pmh0110_i_l3
    l3i=$(fdtget -tx "$dtb" "$rails/regulators-6/ldo3" phandle)
    l1d=$(fdtget -tx "$dtb" "$rails/regulators-1/ldo1" phandle)
    l4f=$(fdtget -tx "$dtb" "$rails/regulators-2/ldo4" phandle)
    expect x "$usb" vdd-refgen-supply "$l3i"
    expect x "$ufs" vdda-refgen-supply "$l3i"
    expect x "$usb" vdda12-supply "$l1d"
    expect x "$ufs" vdda-pll-supply "$l1d"
    expect x "$usb" vdd-supply "$l4f"
    expect s "$adc" compatible qcom,spmi-adc5-gen4
    channel=$(fdtget -tx "$dtb" "$adc" phandle)
    expect x "$adc/channel@2703" reg 2703
    expect x "$alarm" io-channels "$channel 2703"
}

dtb=$2
check_common
expect s /soc@0/pcie@1c00000 status disabled
expect s "$pcie" status disabled

# Unmodified base plus the optional fragment, without changing Kbuild inputs.
cc -E -nostdinc -I "$board" -I "$src/scripts/dtc/include-prefixes" \
    -undef -D__DTS__ -x assembler-with-cpp -o "$tmp/radio.dts" - <<'DTS'
#include "kaanapali-honor-ylp-w00.dts"
#include "honor-ylp-w00-dual-radio.dtsi"
DTS
dtb="$tmp/radio.dtb"
# Use Kbuild's default warning classes for the inherited address layout.
dtc -I dts -O dtb -b 0 -Wno-unique_unit_address -Wno-unit_address_vs_reg \
    -Wno-avoid_unnecessary_addr_size -o "$dtb" "$tmp/radio.dts"
check_common
expect s /soc@0/pcie@1c00000 status okay
expect s "$pcie" status okay
expect x "$pcie" vdda-phy-supply "$l3i"
expect x "$pcie" vdda-pll-supply "$l1d"
echo 'Verified base and dual-radio DT wiring (USB, UFS, PCIe0 and PMIC temperature)'
