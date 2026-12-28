# SPDX-License-Identifier: GPL-2.0-only
# Reuse the public board wiring without its locked appliance profile.
{ board, settings }:
{ config, lib, pkgs, modulesPath, ... }:
let
  gnome = settings.profile == "gnome";
  dhcp = settings.network == "dhcp";
  ssh = settings.ssh_key != null;
  has = name: builtins.elem name settings.components;
  daily = has "daily";
  extraPackages = map (name:
    let pkg = lib.attrByPath (lib.splitString "." name) null pkgs;
    in if lib.isDerivation pkg then pkg
       else throw ("Unknown or non-package nixpkgs attribute: " + name))
    settings.packages;
  handoff = import (board + "/readiness/handoff.nix");
  snapshot = "/var/lib/ylp-private/board.bin";
  record = "/var/lib/ylp-private/ylp-macbt.bin";
  radio = (import (board + "/readiness/radio.nix") {
    radioStart = builtins.readFile ./radio-start.sh;
  }) { inherit pkgs; };
  # Keep the actual services in /run as supplied by the boot volume.
  pogoConditions = {
    overrideStrategy = "asDropin";
    text = ''
      [Unit]
      ConditionFileNotEmpty=${snapshot}
    '';
  };
  sensorReady = pkgs.writeText "ylp-sensor-ready.py" (
    builtins.readFile (board + "/readiness/sensor-ready.py") + ''
      import select
      import socket
      import subprocess
      from pathlib import Path

      secure = Path("/dev/fastrpc-adsp-secure").is_char_device
      stopped = Path("sensors-stopped")
      if stopped.exists():
          reuse_ready(Path("/"), secure)
          stopped.unlink()
      else:
          with socket.socket(socket.AF_NETLINK, socket.SOCK_DGRAM, 15) as sock:
              sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1024 * 1024)
              sock.bind((0, 1))
              def event(timeout):
                  if not select.select([sock], [], [], timeout)[0]:
                      return {}
                  buf, peer = sock.recvfrom(16384)
                  if peer[0] != 0:
                      return {}
                  return dict(item.split("=", 1) for item in buf.decode(errors="replace").split("\0")
                              if "=" in item)
              def insert():
                  subprocess.run(["insmod", "./fastrpc.ko"], check=True)
              wait_ready(Path("/"), event, insert, secure)
    '');
in {
  imports = [
    (board + "/hardware/ylp-w00.nix")
    (board + "/readiness/usb.nix")
  ] ++ lib.optionals gnome [
    (board + "/desktop/brightness.nix")
    (board + "/readiness/touch.nix")
    (board + "/readiness/light.nix")
  ] ++ lib.optional (!gnome) "${modulesPath}/profiles/minimal.nix"
    ++ lib.optionals daily [
      (import ./daily-audio.nix { inherit board; })
      (board + "/media/ylp-camera.nix")
      (board + "/desktop/sleep.nix")
    ];

  # fs18 accepts this exact prefix regardless of the user's network hostname.
  system.name = "ylp-w00";
  system.stateVersion = "26.11";
  boot.kexec.enable = false;
  fileSystems."/" = {
    device = "/dev/disk/by-label/YLP-ROOTFS";
    fsType = "ext4";
    noCheck = true;
  };
  time.timeZone = settings.timezone;
  i18n.defaultLocale = settings.locale;
  networking = {
    hostName = settings.hostname;
    useDHCP = dhcp && !gnome;
    usePredictableInterfaceNames = false;
    # Preserve the stage 1 USB management link on both desktop profiles.
    dhcpcd.denyInterfaces = lib.optional (dhcp && !gnome) "usb*";
    networkmanager = {
      enable = gnome && dhcp;
      unmanaged = [ "driver:g_ether" "interface-name:usb*" ];
    };
  };
  systemd.generators.systemd-gpt-auto-generator = "/dev/null";
  systemd.units = (lib.genAttrs [
    "boot.mount" "boot.automount" "boot-efi.mount" "boot-efi.automount" "efi.mount" "efi.automount"
  ] (_: { enable = false; })) // {
    "ylp-pogo.service" = pogoConditions;
    "ylp-cover.service" = pogoConditions;
  };
  assertions = [{
    assertion = lib.all (path: !(builtins.hasAttr path config.fileSystems)) [ "/boot" "/boot/efi" "/efi" ];
    message = "Firmware boot partitions remain unmounted in the YLP layout.";
  }];
  users.mutableUsers = false;
  users.allowNoPasswordLogin = false;
  users.users.root.hashedPassword = "!";
  users.users.${settings.username} = {
    isNormalUser = true;
    uid = 1000;
    extraGroups = [ "wheel" "video" "audio" ] ++ lib.optional (gnome && dhcp) "networkmanager";
    openssh.authorizedKeys.keys = lib.optional ssh settings.ssh_key;
  } // (if settings.password then {
    hashedPasswordFile = "/var/lib/ylp/user-password.hash";
  } else { hashedPassword = "!"; });
  security.sudo.wheelNeedsPassword = true;
  services.openssh = {
    enable = ssh;
    settings = {
      PermitRootLogin = "no";
      PasswordAuthentication = false;
      KbdInteractiveAuthentication = false;
      AllowUsers = [ settings.username ];
    };
  };
  services.displayManager.gdm.enable = gnome;
  services.displayManager.gdm.autoSuspend = false;
  systemd.services.ylp-brightness = lib.mkIf gnome {
    unitConfig.ConditionPathExists = handoff.marker;
  };
  systemd.services.ylp-cabl = lib.mkIf gnome {
    unitConfig.ConditionPathExists = lib.mkForce [ handoff.marker "/dev/ylp-cabl" ];
  };
  # The daily profile imports the real guarded policy. The starter profile
  # lacks the protected PCM40 owner and therefore disables suspend.
  systemd.sleep.settings.Sleep = lib.mkIf (!daily) {
    AllowSuspend = false;
    AllowHibernation = false;
    AllowHybridSleep = false;
    AllowSuspendThenHibernate = false;
  };
  fonts.packages = lib.optional (gnome && lib.hasPrefix "zh" settings.locale) pkgs.noto-fonts-cjk-sans;
  hardware.bluetooth.enable = dhcp;
  hardware.bluetooth.powerOnBoot = false;
  services.udev.extraRules = ''
    # Mark the fixed board controller's firmware partitions non-automountable
    # and read-only. Do not set the whole disk read-only (the live root needs it).
    ACTION=="add|change", SUBSYSTEM=="block", KERNELS=="1d84000.ufs", GOTO="ylp_local_ufs"
    GOTO="ylp_local_ufs_end"
    LABEL="ylp_local_ufs"
    ENV{UDISKS_IGNORE}="1"
    ENV{DEVTYPE}=="disk", OWNER:="root", GROUP:="root", MODE:="0400"
    ENV{DEVTYPE}!="partition", GOTO="ylp_local_ufs_end"
    ENV{PARTNAME}=="userdata", ATTR{partition}=="65", GOTO="ylp_local_ufs_end"
    ENV{PARTNAME}=="abl_a|abl_b|efisp", ENV{SYSTEMD_READY}="0"
    OWNER:="root", GROUP:="root", MODE:="0400", RUN+="${lib.getExe' pkgs.util-linux "blockdev"} --setro $devnode"
    LABEL="ylp_local_ufs_end"

    ACTION=="add|change", SUBSYSTEM=="input", KERNEL=="event*", \
      ATTRS{name}=="HONOR Smart Touch Consumer Control", \
      ATTRS{id/bustype}=="0006", ATTRS{id/vendor}=="09c6", \
      ATTRS{id/product}=="0514", ATTRS{id/version}=="0000", \
      ENV{KEYBOARD_KEY_c0224}="esc", RUN{builtin}+="keyboard"
    SUBSYSTEM=="backlight", KERNEL=="ylp-panel", ENV{ID_BACKLIGHT_CLAMP}="1%%"
    ACTION=="add", SUBSYSTEM=="rpmsg", ATTR{name}=="fastrpcglink-apps-dsp", ENV{OF_FULLNAME}=="/soc@0/remoteproc@6800000/glink-edge/fastrpc", TAG+="systemd", ENV{SYSTEMD_WANTS}+="ylp-sensors.service"
  '';
  systemd.services.ylp-serial = radio.systemd.services.ylp-serial // {
    unitConfig = {
      ConditionPathExists = handoff.marker;
      ConditionFileNotEmpty = [ "|${snapshot}" ] ++ lib.optional dhcp "|${record}";
    };
  };
  systemd.services.ylp-radio = lib.mkIf dhcp (radio.systemd.services.ylp-radio // {
    unitConfig = {
      ConditionPathExists = handoff.marker;
      ConditionFileNotEmpty = record;
    };
    preStart = ''
      test "$(stat -c '%u:%g:%a:%s' ${record})" = 0:0:600:813
    '';
  });
  systemd.services.ylp-sensors = {
    description = "YLP ADSP sensor registry and IIO";
    unitConfig = {
      ConditionPathExists = handoff.marker;
      ConditionFileNotEmpty = snapshot;
    };
    path = [ pkgs.kmod pkgs.coreutils ];
    preStart = ''
      set -eu
      ${handoff.checkRelease}
      sha256sum --quiet --strict -c SHA256SUMS
      test "$(stat -c '%u:%g:%a' ${snapshot})" = 0:0:600
      chmod 0500 ylp-sensors-pd
      ./ylp-sensors-pd --check ${snapshot}
      if test -f sensors-stopped; then
        test -d sensors-started
      else
        mkdir sensors-started
        test ! -e /sys/module/fastrpc
      fi
      test ! -e /sys/module/ylp_qsh
      exec ${pkgs.python3}/bin/python3 -IB ${sensorReady}
    '';
    postStop = ''
      if test "$SERVICE_RESULT" = success && test "$EXIT_CODE" = exited &&
         test "$EXIT_STATUS" = 0 && test ! -e /sys/module/ylp_qsh; then
        touch sensors-stopped
      fi
    '';
    serviceConfig = {
      Type = "notify";
      WorkingDirectory = handoff.directory;
      ExecStart = "/run/ylp/ylp-sensors-pd --system ${snapshot}";
      ExecStartPost = "${pkgs.kmod}/bin/insmod /run/ylp/ylp_qsh.ko sensors=15";
      ExecStop = "${pkgs.kmod}/bin/rmmod ylp_qsh";
      Restart = "no";
      TimeoutStartSec = "60s";
      TimeoutStopSec = "20s";
      SendSIGKILL = false;
      LimitCORE = 0;
    };
  };
  services.displayManager.defaultSession = lib.mkIf gnome "gnome";
  services.displayManager.autoLogin.enable = false;
  systemd.defaultUnit = lib.mkIf gnome (lib.mkForce "graphical.target");
  hardware.graphics.enable = lib.mkIf gnome true;
  services.desktopManager.gnome.enable = gnome;
  services.gnome.core-apps.enable = false;
  services.gnome.gnome-initial-setup.enable = false;
  # The board retains Android and recovery partitions. Keep file managers
  # from mounting discovered filesystems when the user starts a session.
  services.udisks2.enable = lib.mkForce false;
  programs.dconf.profiles.user.databases = lib.mkIf gnome [{
    settings."org/gnome/desktop/media-handling" = {
      automount = false;
      automount-open = false;
      autorun-never = true;
    };
  }];
  services.pipewire = lib.mkIf (has "media") {
    enable = true;
    alsa.enable = true;
    pulse.enable = true;
  };
  environment.systemPackages = with pkgs; [
    python3 kmod iproute2 e2fsprogs git
  ] ++ lib.optionals gnome [ nautilus gnome-console ]
    ++ lib.optional (has "browser") firefox
    ++ lib.optional (has "media") mpv
    ++ lib.optionals (has "development") [ gcc gnumake pkg-config ]
    ++ lib.optional (has "droidloom") android-tools
    ++ extraPackages;

  nix.enable = true;
  nix.channel.enable = false;
  # Direct path interpolation prefixes another store hash on every re-evaluation.
  nix.nixPath = [
    "nixpkgs=${builtins.path { path = pkgs.path; name = "source"; }}"
    "nixos-config=/etc/nixos/configuration.nix"
  ];
  nix.settings.experimental-features = [ "nix-command" "flakes" ];
  system.switch.enable = true;

  # make-ext4-fs supplies this registration. Keep the existing fs18 profile
  # symlinks and only remove the input after the complete import succeeds.
  systemd.services.ylp-register = {
    description = "Register the YLP image's initial Nix closure";
    unitConfig = {
      DefaultDependencies = false;
      ConditionPathExists = "/nix-path-registration";
    };
    requiredBy = [ "sysinit.target" "nix-daemon.socket" "nix-daemon.service" ];
    before = [ "sysinit.target" "shutdown.target" "nix-daemon.socket" "nix-daemon.service" ];
    after = [ "local-fs.target" ];
    conflicts = [ "shutdown.target" ];
    restartIfChanged = false;
    serviceConfig = { Type = "oneshot"; RemainAfterExit = true; };
    script = ''
      set -eu
      export NIX_REMOTE=local
      ${config.nix.package}/bin/nix-store --load-db < /nix-path-registration
      ${config.nix.package}/bin/nix-store -qR /run/current-system >/dev/null
      rm /nix-path-registration
    '';
  };
}
