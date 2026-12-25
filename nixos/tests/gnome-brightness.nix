# SPDX-License-Identifier: GPL-2.0-only
# Run upstream and board-patched methods with GJS and real GLib variants.
{ source ? (import ../../shell.nix).nixpkgsSource }:
let
  host = import (import ../../shell.nix).nixpkgsSource {};
  base = import source {};
  module = import ../desktop/brightness.nix { config.services.desktopManager.gnome.enable = true; inherit (base) lib; pkgs = base; };
  dropin = module.systemd.user.units."org.gnome.Shell@.service";
  overlay = host.lib.removeSuffix "\n" (host.lib.last (host.lib.splitString "G_RESOURCE_OVERLAYS=" dropin.content.text));
in
assert base.gnome-shell.version == "51.1";
assert !(host.lib.hasInfix "PATH=" dropin.content.text);
assert dropin.condition && host.lib.hasPrefix "/org/gnome/shell/misc=/nix/store/" overlay;
host.runCommand "ylp-brightness-replay" { nativeBuildInputs = [ host.gjs ]; } ''
  mkdir -p "$out"
  ${host.glib.dev}/bin/gresource extract ${base.gnome-shell}/lib/gnome-shell/libshell-51.so \
    /org/gnome/shell/misc/brightnessManager.js > before.js
  js="$out/brightnessManager.js"
  G_RESOURCE_OVERLAYS="${overlay}" gjs -c \
    'const f = imports.gi.Gio.File.new_for_uri("resource:///org/gnome/shell/misc/brightnessManager.js"); imports.gi.GLib.file_set_contents(ARGV[0], f.load_contents(null)[1]);' "$js"

  for version in upstream candidate; do
    src="$js"
    if [ "$version" = upstream ]; then src=before.js; fi
    {
      sed -n '/^class MonitorId {$/,/^}$/p' "$src"
      echo 'class State {'
      sed -n '/^    _loadBrightnesses() {$/,/^    _monitorsChanged() {$/ { /_monitorsChanged/d; p; }' "$src"
      echo '}'
      cat ${./gnome-brightness.js}
    } > check.js
    gjs check.js "$version" > "$out/$version.log"
    cat "$out/$version.log"
  done
''
