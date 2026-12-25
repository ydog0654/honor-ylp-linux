{ config, pkgs, lib, ... }:
let
  cfg = config.services.ylp-cabl;
  python = pkgs.python3.withPackages (p: [ p.pygobject3 ]);
in {
  options.services.ylp-cabl = {
    enable = lib.mkEnableOption "YLP content adaptive backlight" // {
      default = true;
      example = false;
    };
    mode = lib.mkOption {
      type = lib.types.enum [ "Identity" "Mild" "Low" "Medium" "High" ];
      default = "Medium";
    };
  };
  config = lib.mkIf cfg.enable {
    systemd.services.ylp-cabl = {
      description = "YLP adaptive panel brightness";
      wantedBy = [ "graphical.target" ];
      after = [ "ylp-brightness.service" "systemd-logind.service" ];
      requires = [ "ylp-brightness.service" "systemd-logind.service" ];
      unitConfig.ConditionPathExists = "/dev/ylp-cabl";
      environment.GI_TYPELIB_PATH = "${lib.getLib pkgs.glib}/lib/girepository-1.0";
      serviceConfig = {
        ExecStart = "${python}/bin/python3 -IB ${./ylp-cabl.py} ${cfg.mode}";
        CapabilityBoundingSet = [ "CAP_SYS_ADMIN" ];
        DevicePolicy = "closed";
        DeviceAllow = [ "/dev/ylp-cabl rw" ];
        ProtectSystem = "strict";
        ProtectHome = true;
        NoNewPrivileges = true;
        LimitCORE = 0;
        Restart = "no";
      };
    };
  };
}
