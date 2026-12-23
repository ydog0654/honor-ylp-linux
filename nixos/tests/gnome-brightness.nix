# SPDX-License-Identifier: GPL-2.0-only
# Run upstream and board-patched methods with GJS and real GLib variants.
{ source ? (import ../../shell.nix).nixpkgsSource }:
let
  host = import (import ../../shell.nix).nixpkgsSource {};
  base = import source {};
  module = import ../desktop/brightness.nix { inherit (base) lib; pkgs = base; };
  tablet = import source { inherit (module.nixpkgs) overlays; };
  shell = tablet.gnome-shell;
  patch = host.lib.removePrefix base.gnome-shell.postPatch shell.postPatch;
in
assert base.gnome-shell.version == "51.1";
assert patch != "" && patch != shell.postPatch;
host.runCommand "ylp-brightness-replay" { nativeBuildInputs = [ host.gjs ]; } ''
  mkdir -p "$out"
  js=js/misc/brightnessManager.js
  tar -xf ${shell.src} --strip-components=1 "gnome-shell-${shell.version}/$js"
  cp "$js" before.js
  ${patch}
  cp "$js" "$out/brightnessManager.js"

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
