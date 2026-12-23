#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
here=$(dirname "$(realpath "$0")")
tmp=$(mktemp -d)
trap 'rm -f "$tmp/port.inc" "$tmp/test"; rmdir "$tmp"' EXIT
sed '/^#include /d; /^static const struct kernel_param_ops/,$d' "$here/ylp_usb_auto.c" > "$tmp/port.inc"
cc -std=gnu23 -O2 -Wall -Werror -I"$tmp" "$here/mock.c" -o "$tmp/test"
for scenario in native sdp cdp typec typec_dcp typec_unknown typec_cancel typec_timeout typec_wall wall unsupported missed detach_error soccp_sleep supply_error activate_error no_config cold_offline cold_wall cold_typec cold_cancel cold_timeout cold_cross known_cross; do
    "$tmp/test" "$scenario"
done
