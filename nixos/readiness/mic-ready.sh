# Started on the capture node, including when it exists at coldplug.
# snd_card_register publishes the PCM device before its proc entries.
set -eu
test ! -d /run/ylp-mic-ready || exit 0
while ! test -e /proc/asound/YLPW00Mic1/pcm2c/sub0/status; do
  set -- /dev/snd/pcmC*D2c
  test -e "$1" || exit 1
  sleep 0.1
done
mkdir /run/ylp-mic-ready
