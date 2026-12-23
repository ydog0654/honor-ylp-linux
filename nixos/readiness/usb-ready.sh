# Called after successful NCM reconciliation. ONLINE and USB_TYPE can
# issue GLINK reads. The configured PC path needs neither property here.
set -eu
state=/sys/class/power_supply/qcom-battmgr-usb/device/telemetry_state
udc=/sys/class/udc/a600000.usb/state
online=/sys/class/power_supply/qcom-battmgr-usb/online
usb_type=/sys/class/power_supply/qcom-battmgr-usb/usb_type
test -d /run/ylp && ! test -e /run/ylp/pc-seen || exit 0
# A Type-C data graph makes the kernel the sole owner. The provider-only
# overlay deliberately has no switch and still uses the existing watcher.
if test -e /sys/bus/platform/devices/a600000.usb/of_node/usb-role-switch; then
  mkdir /run/ylp/pc-seen
  exit 0
fi
test -r "$state" && grep -q '^up=1 retired=0 ' "$state" || exit 0
test -r "$udc" || exit 0
port=$(cat "$udc") || exit 0
case "$port" in
  configured) ;;
  "not attached")
    test -r "$online" || exit 0
    present=$(cat "$online") || exit 0
    case "$present" in
      0) ;;
      1) test -r "$usb_type" && grep -Eq '\[(DCP|Unknown|C)\]' "$usb_type" || exit 0 ;;
      *) exit 0 ;;
    esac
    ;;
  *) exit 0 ;;
esac
mkdir /run/ylp/pc-seen
if ! touch /run/ylp/pc-ready; then
  rmdir /run/ylp/pc-seen
  exit 1
fi
