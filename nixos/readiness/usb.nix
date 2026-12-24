{ pkgs, ... }:
let
  handoff = import ./handoff.nix;
  ready = pkgs.writeShellScript "ylp-usb-ready" (builtins.readFile ./usb-ready.sh);
  reconcile = pkgs.writeShellScript "ylp-ncm" (builtins.readFile ./ncm);
in
{
  # Preserve the existing random address and kernel-assigned interface name
  # when udev cold-plugs the already live gadget during stage 2.
  environment.etc."systemd/network/10-ylp-ncm.link".text = ''
    [Match]
    Driver=g_ether
    [Link]
    MACAddressPolicy=none
  '';
  systemd.services.ylp-ncm = {
    description = "Maintain the inherited YLP USB network";
    wantedBy = [ "multi-user.target" ];
    after = [ "sys-kernel-config.mount" ];
    before = [ "sshd.service" ];
    unitConfig.ConditionPathExists = [
      handoff.marker
      "!/run/ylp-virt-test"
    ];
    path = with pkgs; [ coreutils gnugrep iproute2 util-linux ];
    # Do not block multi-user on a late UDC. Never teardown on service stop.
    script = ''
      while true; do
        if ${reconcile}; then
          if ! test -e /run/ylp/pc-seen; then
            ${ready} || echo 'USB watcher gate failed' >&2
          fi
        else
          rc=$?
          test "$rc" = 75 || exit "$rc"
        fi
        sleep 2
      done
    '';
  };

  systemd.paths.ylp-usb-auto = {
    wantedBy = [ "multi-user.target" ];
    pathConfig.PathExists = "/run/ylp/pc-ready";
  };
  systemd.services.ylp-usb-auto = {
    description = "Follow verified PC detach and charger return events";
    after = [ "ylp-ncm.service" "sshd.service" ];
    serviceConfig = handoff.oneshot;
    script = ''
      set -eu
      cd ${handoff.directory}
      mv -T pc-ready usb-started
      ${handoff.checkRelease}
      ${pkgs.coreutils}/bin/sha256sum -c SHA256SUMS
      ${pkgs.kmod}/bin/insmod ylp_usb_auto.ko
      echo arm > /sys/module/ylp_usb_auto/parameters/control
    '';
  };
}
