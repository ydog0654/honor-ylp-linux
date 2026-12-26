# SPDX-License-Identifier: GPL-2.0-only
# Evaluate the public ARM64 profile. Run the same policy on a host plugin.
let
  host = import ../../../shell.nix;
  pkgs = import host.nixpkgsSource {};
  evaluate = extra: (import (host.nixpkgsSource + "/nixos/lib/eval-config.nix") {
    system = "aarch64-linux";
    modules = [ ../../configuration.nix ] ++ extra;
  }).config.services.pipewire;
  minimal = evaluate [];
  audio = evaluate [ ./module.nix ];
  rules = audio.wireplumber.extraConfig."60-ylp-mic"."monitor.alsa.rules";
  graph = audio.extraConfig.pipewire."60-ylp-mic";
  raw = (builtins.elemAt rules 1).actions."update-props";
in
assert !(minimal.extraConfig.pipewire ? "60-ylp-mic");
assert audio.enable && audio.wireplumber.enable;
assert builtins.any (p: p.pname or "" == "ylp-voice-filter") audio.extraLadspaPackages;
assert raw."node.name" == (builtins.head graph."context.modules").args."capture.props"."target.object";
pkgs.mkShell {
  inputsFrom = [ host ];
  packages = with pkgs; [ pipewire wireplumber dbus pulseaudio ];
  YLP_FILTER = pkgs.callPackage ./. {};
  YLP_GRAPH = builtins.toJSON graph;
  YLP_RAW = builtins.toJSON raw;
}
