{ lib, ... }:
{
  imports = [ ./cabl.nix ];
  # The fixed DSI panel supplies no EDID. Shell 51.1 serializes the raw
  # nullable MetaMonitor fields as strings. Use Mutter's MetaMonitorSpec
  # fallback on both lookup and save, keeping the connector and color mode.
  nixpkgs.overlays = [
    (_: prev: {
      gnome-shell = prev.gnome-shell.overrideAttrs (old: lib.optionalAttrs (old.version == "51.1") {
        postPatch = (old.postPatch or "") + ''
          substituteInPlace js/misc/brightnessManager.js \
            --replace-fail 'vendor: monitor.get_vendor(),' 'vendor: monitor.get_vendor() ?? "unknown",' \
            --replace-fail 'product: monitor.get_product(),' 'product: monitor.get_product() ?? "unknown",' \
            --replace-fail 'serial: monitor.get_serial(),' 'serial: monitor.get_serial() ?? "unknown",'
        '';
      });
    })
  ];
}
