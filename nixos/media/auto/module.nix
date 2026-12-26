# SPDX-License-Identifier: GPL-2.0-only
# Import on a desktop with a working YLP-W00-Mic1 UCM profile.
{ pkgs, ... }:
let
  card = "YLP-W00-Mic1";
  capture = "Audio/Source";
  pcm = id: "~^(_ucm[0-9A-Fa-f]+[.])?(plug)?hw:${id},2$";
  numbered = { "media.class" = capture; "api.alsa.path" = pcm "[0-9]+"; };
in {
  services.pipewire = {
    enable = true;
    pulse.enable = true;
    alsa.enable = true;
    extraLadspaPackages = [ (pkgs.callPackage ./. {}) ];
    extraConfig.pipewire."60-ylp-mic" = import ./graph.nix;
    wireplumber = {
      enable = true;
      extraConfig."60-ylp-mic"."monitor.alsa.rules" = [
        {
          matches = [
            { "device.name" = "~alsa_card.*"; "api.alsa.card.name" = card; }
            { "device.name" = "~alsa_card.*"; "alsa.card_name" = card; }
            { "device.name" = "~alsa_card.*"; "alsa.id" = "YLPW00Mic1"; }
          ];
          actions."update-props" = {
            "api.alsa.use-acp" = true;
            "api.alsa.use-ucm" = true;
            "api.alsa.soft-mixer" = true;
            "api.acp.disable-pro-audio" = true;
            "device.description" = "YLP-W00 Internal Microphone Array";
          };
        }
        {
          matches = [
            { "media.class" = capture; "api.alsa.path" = pcm "YLPW00Mic1"; }
            (numbered // { "api.alsa.card.name" = card; })
            (numbered // { "alsa.card_name" = card; })
          ];
          actions."update-props" = {
            "node.name" = "alsa_input.ylp_w00.mic3";
            "node.nick" = "Internal Microphone Array";
            "node.description" = "YLP-W00 Internal Microphone Array";
            "priority.session" = 2600;
            "session.suspend-timeout-seconds" = 0.25;
            "audio.format" = "S16LE";
            "audio.rate" = 48000;
            "audio.channels" = 3;
            "audio.position" = "[ AUX0 AUX1 AUX2 ]";
            "channelmix.disable" = true;
            "api.alsa.use-chmap" = false;
            "api.alsa.disable-batch" = true;
            "api.alsa.period-size" = 1920;
            "api.alsa.period-num" = 4;
          };
        }
      ];
    };
  };
}
