# SPDX-License-Identifier: GPL-2.0-only
{ source ? (import ../../shell.nix).nixpkgsSource }:
let
  evaluate = extra: (import (source + "/nixos/lib/eval-config.nix") {
    system = "aarch64-linux";
    modules = [ ../configuration.nix extra ];
  }).config.systemd;
  minimal = (evaluate {}).services;
  gnome.services.desktopManager.gnome.enable = true;
  session = evaluate (gnome // { imports = [ ../readiness/touch.nix ]; });
  desktop = session.services;
  shell = session.user.units."org.gnome.Shell@.service";
  disabled = (evaluate {
    services.desktopManager.gnome.enable = true;
    services.ylp-cabl.enable = false;
  }).services;
in
assert !(minimal ? ylp-cabl) && !(minimal ? ylp-brightness);
assert desktop ? ylp-brightness;
assert shell.overrideStrategy == "asDropin";
assert builtins.match ".*G_RESOURCE_OVERLAYS=/org/gnome/shell/misc=.*" shell.text != null;
assert builtins.match ".*PATH=.*" shell.text == null;
assert desktop.ylp-touch.wantedBy == [ "display-manager.service" ];
assert builtins.elem "display-manager.service" desktop.ylp-touch.after;
assert !(builtins.elem "graphical.target" desktop.ylp-touch.after);
assert builtins.elem "graphical.target" desktop.ylp-cabl.wantedBy;
assert builtins.match ".*ylp-cabl.py Medium" desktop.ylp-cabl.serviceConfig.ExecStart != null;
assert disabled ? ylp-brightness && !(disabled ? ylp-cabl);
true
