# SPDX-License-Identifier: GPL-2.0-only
{ source ? (import ../../shell.nix).nixpkgsSource }:
let
  evaluate = extra: (import (source + "/nixos/lib/eval-config.nix") {
    system = "aarch64-linux";
    modules = [ ../configuration.nix extra ];
  }).config.systemd.services;
  minimal = evaluate {};
  gnome.services.desktopManager.gnome.enable = true;
  desktop = evaluate gnome;
  disabled = evaluate {
    services.desktopManager.gnome.enable = true;
    services.ylp-cabl.enable = false;
  };
in
assert !(minimal ? ylp-cabl) && !(minimal ? ylp-brightness);
assert desktop ? ylp-brightness;
assert builtins.elem "graphical.target" desktop.ylp-cabl.wantedBy;
assert builtins.match ".*ylp-cabl.py Medium" desktop.ylp-cabl.serviceConfig.ExecStart != null;
assert disabled ? ylp-brightness && !(disabled ? ylp-cabl);
true
