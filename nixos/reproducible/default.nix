# SPDX-License-Identifier: GPL-2.0-only
{ configPath, buildSystem ? builtins.currentSystem }:
let
  nixpkgs = (import ../../shell.nix).nixpkgsSource;
  host = import nixpkgs { system = buildSystem; config = {}; overlays = []; };
  board = ../.;
  # This JSON is public configuration. Passwords and hashes must stay out
  # of both the derivation and the resulting Nix store paths.
  input = { packages = []; } // builtins.fromJSON (builtins.readFile (builtins.toPath configPath));
  settings =
    assert builtins.attrNames input == [
      "components" "hostname" "locale" "network" "packages" "password" "profile" "ssh_key" "timezone" "username"
    ];
    assert builtins.isBool input.password;
    assert builtins.isList input.packages;
    assert builtins.all (name: builtins.isString name &&
      builtins.match "[A-Za-z0-9_+-]+([.][A-Za-z0-9_+-]+)*" name != null) input.packages;
    assert (builtins.length (host.lib.unique input.packages)) == builtins.length input.packages;
    assert input.ssh_key == null || builtins.match "ssh-ed25519 [A-Za-z0-9+/]{68}" input.ssh_key != null;
    assert input.password || input.ssh_key != null;
    assert input.profile != "gnome" || input.password;
    assert !(builtins.elem "daily" input.components) || input.profile == "gnome";
    assert builtins.match "[a-z][a-z0-9_-]{0,31}" input.username != null;
    assert !(builtins.elem input.username [ "root" "daemon" "bin" "sys" "sync" "nobody" "nixbld" "sshd" "systemd" "messagebus" "polkituser" "gdm" "users" "wheel" ]);
    assert builtins.match "nixbld[0-9]+" input.username == null;
    assert builtins.match "[A-Za-z][A-Za-z0-9-]{0,62}" input.hostname != null;
    assert !(host.lib.hasSuffix "-" input.hostname);
    assert builtins.isString input.timezone;
    assert builtins.elem input.locale [ "zh_CN.UTF-8" "en_US.UTF-8" ];
    assert (builtins.length (host.lib.unique input.components)) == builtins.length input.components;
    assert builtins.elem input.profile [ "gnome" "minimal" ];
    assert builtins.elem input.network [ "dhcp" "offline" ];
    assert builtins.all (x: builtins.elem x [ "browser" "media" "development" "droidloom" "daily" ]) input.components;
    input;
  droidloom = builtins.elem "droidloom" settings.components;
  daily = builtins.elem "daily" settings.components;
  evaluated = import (nixpkgs + "/nixos/lib/eval-config.nix") {
    system = "aarch64-linux";
    modules = [ (import ./module.nix { inherit board settings; }) ];
  };
  toplevel = evaluated.config.system.build.toplevel;
  # Keep only the public files needed to re-evaluate this system on the tablet.
  modules = builtins.path {
    name = "ylp-board";
    path = board;
    filter = path: kind:
      let rel = host.lib.removePrefix (toString board + "/") path;
      in if kind == "directory" then builtins.elem rel [ "hardware" "desktop" "readiness" ]
        || (droidloom && builtins.elem rel [ "media" "media/droidloom" ])
        || (daily && (rel == "media" || host.lib.hasPrefix "media/" rel))
         else kind == "regular" && (builtins.elem rel [
           "hardware/ylp-w00.nix" "desktop/brightness.nix" "desktop/cabl.nix"
           "desktop/ylp-cabl.nix" "desktop/ylp-cabl.py" "desktop/ylp-brightness.sh"
           "readiness/usb.nix" "readiness/ncm" "readiness/usb-ready.sh"
           "readiness/radio.nix" "readiness/sensor-ready.py"
           "readiness/handoff.nix" "readiness/touch.nix" "readiness/touch-ready.py"
           "readiness/light.nix" "readiness/mic-ready.sh"
           "desktop/sleep.nix" "desktop/sleep.py"
         ] || (droidloom && builtins.match
              "media/droidloom/(000[1-9]-[a-z0-9-]+[.]patch|README[.]md|build[.]sh|patched[.]sha256|qcheck[.]cpp)"
              rel != null) || (daily && host.lib.hasPrefix "media/" rel));
  };
  json = host.writeText "ylp-settings.json" (builtins.toJSON settings);
in {
  inherit toplevel;
  rootfs = host.callPackage (nixpkgs + "/nixos/lib/make-ext4-fs.nix") {
    storePaths = [ toplevel ];
    volumeLabel = "YLP-ROOTFS";
    populateImageCommands = ''
      cd files
      mkdir -p dev etc/nixos nix/var/nix/profiles proc run sbin sys tmp var/lib/ylp
      chmod 1777 tmp
      chmod 0700 var/lib/ylp
      touch etc/NIXOS
      ln -s ${toplevel}/init init
      ln -s ${toplevel}/init sbin/init
      ln -s ${toplevel} nix/var/nix/profiles/system-1-link
      ln -s system-1-link nix/var/nix/profiles/system
      ln -s ${toplevel} nix/var/nix/profiles/ylp-phase1-daily-square-1-link
      ln -s ylp-phase1-daily-square-1-link nix/var/nix/profiles/ylp-phase1-daily-square
      mkdir -p usr/local/lib/systemd/system-generators usr/local/lib/systemd/system
      ln -s /dev/null usr/local/lib/systemd/system-generators/systemd-gpt-auto-generator
      for unit in boot.mount boot.automount boot-efi.mount boot-efi.automount efi.mount efi.automount; do
        ln -s /dev/null "usr/local/lib/systemd/system/$unit"
      done
      install -m0644 ${./radio-start.sh} etc/nixos/radio-start.sh
      install -m0644 ${./module.nix} etc/nixos/module.nix
      install -m0644 ${./daily-audio.nix} etc/nixos/daily-audio.nix
      install -m0644 ${./configuration.nix} etc/nixos/configuration.nix
      install -m0644 ${json} etc/nixos/settings.json
      cp -r ${modules} etc/nixos/board
      chmod -R u+w etc/nixos/board
    '';
  };
}
