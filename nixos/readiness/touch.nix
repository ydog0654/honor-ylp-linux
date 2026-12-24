{ pkgs, ... }:
let
  handoff = import ./handoff.nix;
in {
  # A panel can stay dark indefinitely. Wait after graphical.target and
  # reuse the original module instance on a deferred SPI bind.
  systemd.services.ylp-touch = {
    description = "Confirm T174 input on the ready bonded panel";
    wantedBy = [ "graphical.target" ];
    after = [ "graphical.target" "display-manager.service" "sshd.service" ];
    unitConfig.ConditionPathExists = handoff.marker;
    serviceConfig = {
      Type = "oneshot";
      RemainAfterExit = true;
      TimeoutStartSec = "infinity";
      Restart = "no";
    };
    script = ''
      set -eu
      cd ${handoff.directory}
      ${handoff.checkRelease}
      if test ! -d touch-started; then
        ${pkgs.coreutils}/bin/sha256sum -c SHA256SUMS
        mkdir touch-started
        ${pkgs.kmod}/bin/insmod spi-geni-qcom.ko
        ${pkgs.kmod}/bin/insmod ylp_t174.ko start=1
      fi
      exec ${pkgs.python3}/bin/python3 -IB ${./touch-ready.py}
    '';
  };
  services.udev.extraRules = ''
    ACTION=="bind", SUBSYSTEM=="spi", DRIVER=="ylp-t174-input", ENV{OF_FULLNAME}=="/soc@0/geniqup@ac0000/spi@a88000/touchscreen@0", TAG+="systemd", ENV{SYSTEMD_WANTS}+="ylp-touch.service"
  '';
}
