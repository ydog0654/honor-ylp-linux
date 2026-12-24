# Supply the board-specific radio startup script at integration time.
{ radioStart }:
{ pkgs, ... }:
let
  handoff = import ./handoff.nix;
in {
  systemd.services.ylp-serial = {
    description = "Load the shared YLP PMIC GPIO and serial drivers";
    unitConfig.ConditionPathExists = handoff.marker;
    serviceConfig = handoff.oneshot;
    path = with pkgs; [ coreutils kmod ];
    script = ''
      set -eu
      cd ${handoff.directory}
      ${handoff.checkRelease}
      sha256sum --quiet --strict -c SHA256SUMS
      if ! test -d /sys/module/pinctrl_spmi_gpio; then
        insmod pinctrl-spmi-gpio.ko
      fi
      if ! test -d /sys/module/qcom_geni_serial; then
        insmod qcom_geni_serial.ko
      fi
    '';
  };
  systemd.services.ylp-radio = {
    description = "Start WCN7861 with authenticated board identity";
    wantedBy = [ "multi-user.target" ];
    requires = [ "ylp-serial.service" ];
    after = [ "ylp-serial.service" ];
    before = [ "bluetooth.service" "NetworkManager.service" ];
    unitConfig.ConditionPathExists = handoff.marker;
    serviceConfig = handoff.oneshot;
    path = with pkgs; [ coreutils kmod ];
    script = radioStart;
  };
}
