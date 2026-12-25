{ config, lib, pkgs, ... }:
let
  shell = pkgs.gnome-shell;
  # Keep the cached Shell and extract just its monitor persistence module.
  brightness = pkgs.runCommand "ylp-shell-brightness" {} ''
    mkdir -p "$out"
    js="$out/brightnessManager.js"
    ${pkgs.glib.dev}/bin/gresource extract \
      ${shell}/lib/gnome-shell/libshell-51.so \
      /org/gnome/shell/misc/brightnessManager.js > "$js"
    substituteInPlace "$js" \
      --replace-fail 'vendor: monitor.get_vendor(),' 'vendor: monitor.get_vendor() ?? "unknown",' \
      --replace-fail 'product: monitor.get_product(),' 'product: monitor.get_product() ?? "unknown",' \
      --replace-fail 'serial: monitor.get_serial(),' 'serial: monitor.get_serial() ?? "unknown",'
  '';
in {
  imports = [ ./cabl.nix ];
  # The fixed DSI panel supplies no EDID. Shell 51.1 serializes the raw
  # nullable MetaMonitor fields as strings. Use Mutter's MetaMonitorSpec
  # fallback on both lookup and save, keeping the connector and color mode.
  # A typed service injects a minimal PATH, hiding desktop entry executables.
  # Keep the session manager's environment intact with a literal drop-in.
  systemd.user.units."org.gnome.Shell@.service" =
    lib.mkIf (config.services.desktopManager.gnome.enable && shell.version == "51.1") {
      overrideStrategy = "asDropin";
      text = ''
        [Service]
        Environment=G_RESOURCE_OVERLAYS=/org/gnome/shell/misc=${brightness}
      '';
    };
}
