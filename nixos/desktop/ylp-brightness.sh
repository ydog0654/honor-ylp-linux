# SPDX-License-Identifier: GPL-2.0-only
# Run once before GDM, before the native load job. Its save runs before gate closure. No brightness writes.
set -eu
gate=/sys/module/ylp_syr73758/parameters/allow_updates
panel=/sys/class/backlight/ylp-panel
# This attribute is published only after the bonded post-video callback.
# Its value is unrelated to brightness. Never change the mode here.
set -- /sys/class/drm/card[0-9]*/device/ylp_allow_165hz
test "$#" = 1 && test -e "$1" || exit 1
connector=${1%/device/*}-DSI-1
test "$(cat "$connector/enabled")" = enabled
test "$(cat "$connector/dpms")" = On
test "$(cat "$panel/type")" = raw
test "$(cat "$panel/max_brightness")" = 4095
test "$(cat "$panel/bl_power")" = 0
level=$(cat "$panel/brightness")
test "$level" -ge 57
test "$level" -le 4095
test "$(cat "$panel/actual_brightness")" = "$level"
test "$(cat "$gate")" = N
printf 'Y\n' >"$gate"
test "$(cat "$gate")" = Y
