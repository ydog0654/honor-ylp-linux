# Stage 1 hands these paths to systemd. Keep each consumer's checksum
# flags and its position relative to the one-shot claim in the unit.
{
  marker = "/run/ylp-usb-handoff";
  directory = "/run/ylp";
  checkRelease = ''test "$(uname -r)" = "$(cat release)"'';
  oneshot = { Type = "oneshot"; RemainAfterExit = true; };
}
