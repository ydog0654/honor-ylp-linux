{ config, lib, ... }:
{
  imports = [ ./ylp-cabl.nix ];
  systemd.services.ylp-brightness = lib.mkIf
    (config.services.desktopManager.gnome.enable || config.services.ylp-cabl.enable) {
    description = "Allow desktop brightness changes on the active YLP panel";
    wantedBy = [ "display-manager.service" ];
    before = [ "display-manager.service" "systemd-backlight@backlight:ylp-panel.service" "sysinit.target" "shutdown.target" ];
    requiredBy = [ "systemd-backlight@backlight:ylp-panel.service" ];
    unitConfig.DefaultDependencies = false;
    conflicts = [ "shutdown.target" ];
    serviceConfig = { Type = "oneshot"; RemainAfterExit = true; Restart = "no"; };
    script = builtins.readFile ./ylp-brightness.sh;
    preStop = ''
      echo N > /sys/module/ylp_syr73758/parameters/allow_updates
    '';
  };
}
