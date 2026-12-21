# SPDX-License-Identifier: GPL-2.0-only
{ pkgs, ... }:
{
  hardware.sensor.iio.enable = true;
  # QSH owns the FastRPC listener. Only export its existing light channel
  # to the desktop. Do not start another SSC client or change rotation.
  hardware.sensor.iio.package = pkgs.symlinkJoin {
    name = "ylp-iio-light";
    paths = [ pkgs.iio-sensor-proxy ];
    postBuild = ''
      rule="$out/lib/udev/rules.d/80-iio-sensor-proxy.rules"
      test -L "$rule"
      rm "$rule"
      echo 'ACTION=="add|change", SUBSYSTEM=="iio", ATTR{name}=="ylp-qsh-light", TEST=="in_illuminance_raw", ENV{IIO_SENSOR_PROXY_TYPE}="iio-poll-als", TAG+="systemd", ENV{SYSTEMD_WANTS}+="iio-sensor-proxy.service"' > "$rule"
    '';
  };
}
