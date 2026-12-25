{ config, lib, modulesPath, ... }:
{
  imports = [
    ./hardware/ylp-w00.nix
    ./desktop/brightness.nix
    "${modulesPath}/profiles/image-based-appliance.nix"
  ];

  # Keep the appliance headless; a GNOME configuration gets Medium automatically.
  services.ylp-cabl.enable = lib.mkDefault config.services.desktopManager.gnome.enable;

  networking.hostName = "ylp-w00";
  networking.useDHCP = false;
  system.stateVersion = "26.11";
  # Stage 2 is observed through the boot test. Keep all login passwords locked.
  users.allowNoPasswordLogin = true;
  users.users.root.hashedPassword = "!";

  fileSystems."/" = {
    device = "/dev/disk/by-label/YLP-ROOTFS";
    fsType = "ext4";
  };
}
