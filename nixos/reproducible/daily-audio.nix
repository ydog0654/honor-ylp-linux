# SPDX-License-Identifier: GPL-2.0-only
# Connect the repository's open audio components to the *paired* stage1
# PCM40 owner. No factory tuning, calibration blobs or identity is embedded.
{ board }:
{ pkgs, lib, config, ... }:
let
  media = board + "/media";
  # The pinned stage2 input uses PipeWire 1.6.11. The public standalone
  # optional-dp helper selects 1.6.12; the same patch passed a zero-fuzz
  # dry run on this exact 1.6.11 source. Keep the distribution mixer profile
  # and every other SPA plugin unchanged.
  alsaSpa = assert pkgs.pipewire.version == "1.6.11"; pkgs.stdenv.mkDerivation {
    pname = "ylp-alsa-spa";
    inherit (pkgs.pipewire) src version;
    nativeBuildInputs = [ pkgs.meson pkgs.ninja pkgs.pkg-config pkgs.python3 ];
    buildInputs = [ pkgs.alsa-lib pkgs.systemdLibs ];
    patches = [ (media + "/optional-dp/optional-dp.patch") ];
    patchFlags = [ "-p1" "--fuzz=0" ];
    mesonFlags = [
      "-Dauto_features=disabled" "-Ddbus=disabled" "-Dflatpak=disabled"
      "-Dtests=disabled" "-Dexamples=disabled" "-Dsession-managers="
      "-Dalsa=enabled" "-Dudev=enabled" "-Dcompress-offload=enabled"
      "-Dudevrulesdir=lib/udev/rules.d"
    ];
    buildPhase = ''ninja -j"$NIX_BUILD_CORES" spa/plugins/alsa/libspa-alsa.so'';
    installPhase = ''
      install -Dm755 spa/plugins/alsa/libspa-alsa.so "$out/alsa/libspa-alsa.so"
      ln -s ${pkgs.pipewire}/share "$out/share"
    '';
  };
  # The three ADC/decimator routes are board hardware facts from the
  # tested MM3 configuration, in ALSA channel order: AMIC3, AMIC1, AMIC5.
  # Generate the UCM configuration instead of depending on a private tree.
  lanes = [
    { tx = 3; adc = 4; amic = "CH4_AMIC3"; reset = "CH4_AMIC5"; dec = 1; swr = "SWR_MIC9"; }
    { tx = 0; adc = 1; amic = "CH1_AMIC1"; reset = "CH1_AMIC1"; dec = 2; swr = "SWR_MIC4"; }
    { tx = 1; adc = 2; amic = "CH2_AMIC5"; reset = "CH2_AMIC2"; dec = 3; swr = "SWR_MIC5"; }
  ];
  cs = name: value: ''cset "name='${name}' ${toString value}"'';
  enableLane = l: let a = toString l.adc; d = toString l.dec; t = toString l.tx; in [
    (cs "TX${t} MODE" "ADC_LP") (cs "ADC${a} MUX" l.amic)
    (cs "ADC${a} Volume" 12) (cs "TX_DEC${d} Volume" 84)
    (cs "ADC${a}_MIXER Switch" 1) (cs "TX DEC${d} MUX" "SWR_MIC")
    (cs "TX_AIF1_CAP Mixer DEC${d}" 1) (cs "ADC${a} Switch" 1)
    (cs "TX SMIC MUX${d}" l.swr)
  ];
  disableLane = l: let a = toString l.adc; d = toString l.dec; t = toString l.tx; in [
    (cs "TX SMIC MUX${d}" "ZERO") (cs "ADC${a} Switch" 0)
    (cs "TX_AIF1_CAP Mixer DEC${d}" 0) (cs "TX DEC${d} MUX" "MSM_DMIC")
    (cs "ADC${a}_MIXER Switch" 0) (cs "TX_DEC${d} Volume" 84)
    (cs "ADC${a} Volume" 0) (cs "ADC${a} MUX" l.reset) (cs "TX${t} MODE" "ADC_INVALID")
  ];
  mm3 = "MultiMedia3 Mixer TX_CODEC_DMA_TX_3";
  dp = "DISPLAY_PORT_RX_0 Audio Mixer MultiMedia5";
  sequence = lib.concatStringsSep "\n        ";
  hifi = pkgs.writeText "HiFi.conf" ''
    SectionVerb {
      EnableSequence [
        ${sequence (lib.concatMap enableLane lanes ++ [ (cs mm3 1) ])}
      ]
      DisableSequence [
        ${sequence ([ (cs mm3 0) ] ++ lib.concatMap disableLane (lib.reverseList lanes))}
      ]
      Value { TQ "HiFi" }
    }
    SectionDevice."Mic" {
      Comment "Internal Microphone Array"
      Value {
        CapturePCM "hw:YLPW00Mic1,2"
        CaptureChannels 3
        CaptureRate 48000
        CapturePriority 200
      }
    }
    If.dp {
      Condition { Type ControlExists Control "name='${dp}'" }
      True {
        SectionVerb {
          EnableSequence [ ${cs dp 1} ]
          DisableSequence [ ${cs dp 0} ]
        }
        SectionDevice."HDMI0" {
          Comment "USB-C DisplayPort audio"
          Value {
            PlaybackPCM "hw:YLPW00Mic1,4"
            PlaybackChannels 2
            PlaybackRate 48000
            PlaybackPriority 200
            JackControl "DP0 Jack"
          }
        }
      }
    }
  '';
  card = pkgs.writeText "YLP-W00-Mic1.conf" ''
    Syntax 4
    SectionUseCase."HiFi" {
      File "/YLP-W00-Mic1/HiFi.conf"
      Comment "Built-in microphones"
    }
  '';
  ucm = pkgs.runCommand "ylp-w00-ucm2" {} ''
    mkdir -p "$out"
    cp -r ${pkgs.alsa-ucm-conf}/share/alsa/ucm2/. "$out/"
    chmod -R u+w "$out"
    mkdir -p "$out/YLP-W00-Mic1" "$out/conf.d/kaanapali"
    install -m644 ${card} "$out/YLP-W00-Mic1/YLP-W00-Mic1.conf"
    install -m644 ${hifi} "$out/YLP-W00-Mic1/HiFi.conf"
    ln -s ../../YLP-W00-Mic1/YLP-W00-Mic1.conf "$out/conf.d/kaanapali/kaanapali.conf"
  '';
  # Reuse the public LADSPA and routing recipes. The PCM40 protection
  # driver owns the hardware. Speaker DSP here is only a signal filter.
  curve = pkgs.callPackage (media + "/speaker/curve.nix") {};
  tone = pkgs.stdenv.mkDerivation {
    pname = "ylp-speaker-tone";
    version = "9";
    dontUnpack = true;
    buildPhase = ''
      cp ${media + "/speaker/mec.h"} mec.h
      cp ${media + "/speaker/piano.h"} piano.h
      $CC -iquote . -std=c11 -Wall -Wextra -Werror -O2 -fPIC -shared \
        -I${pkgs.pipewire.src}/spa/plugins/filter-graph ${media + "/speaker/tone.c"} \
        -o ylp_tone.so -lm -Wl,-z,defs
    '';
    installPhase = ''install -Dm755 ylp_tone.so "$out/lib/ladspa/ylp_tone.so"'';
  };
  volume = builtins.fromJSON (builtins.readFile (media + "/speaker/volume.json"));
  graph = volume // {
    nodes = volume.nodes ++ [{
      type = "ladspa"; name = "ylp"; plugin = "ylp_tone"; label = "ylp_tone";
      control.Standard = 1;
    }];
    links = [
      { output = "left:Out"; input = "ylp:L"; }
      { output = "right:Out"; input = "ylp:R"; }
    ];
    outputs = [ "ylp:OutL" "ylp:OutR" ];
  };
  pcm40 = "/sys/module/ylp_pcm40/parameters";
in {
  imports = [ (media + "/auto/module.nix") ];
  environment.systemPackages = [
    (pkgs.writeShellApplication {
      name = "ylp-speaker-effect";
      runtimeInputs = [ pkgs.pipewire pkgs.jq ];
      text = builtins.readFile (media + "/speaker/control.sh");
    })
  ];
  services.pipewire = {
    extraLadspaPackages = [ curve tone ];
    extraConfig.pipewire."59-ylp-six"."context.objects" = [{
      factory = "adapter";
      flags = [ "nofail" ];
      args = {
        "factory.name" = "api.alsa.pcm.sink";
        "node.name" = "alsa_output.ylp_w00.six";
        "node.description" = "YLP-W00 Internal Speakers";
        "node.nick" = "Six Speakers";
        "media.class" = "Audio/Sink";
        "device.class" = "sound";
        "api.alsa.path" = "hw:YLPSpk40,0";
        "api.alsa.period-size" = 384;
        "api.alsa.period-num" = 16;
        "api.alsa.headroom" = 960;
        "api.alsa.soft-mixer" = true;
        "audio.format" = "S16LE";
        "audio.channels" = 2;
        "audio.rate" = 48000;
        "audio.position" = [ "FL" "FR" ];
        "node.pause-on-idle" = false;
        "session.suspend-timeout-seconds" = 1;
        "priority.session" = 2400;
        "audioconvert.filter-graph.1" = graph;
      };
    }];
    # Prevent ACP from exposing an alternative unprotected adapter.
    wireplumber.extraConfig."59-ylp-protected-speakers"."monitor.alsa.rules" = [{
      matches = [{ "api.alsa.card.name" = "YLP-W00 Speakers"; } { "alsa.id" = "YLPSpk40"; }];
      actions."update-props"."device.disabled" = true;
    }];
  };
  systemd.user.services.wireplumber.environment = {
    ALSA_CONFIG_UCM2 = "${ucm}";
    SPA_PLUGIN_DIR = lib.mkForce ("${alsaSpa}:" +
      (config.systemd.user.services.pipewire.environment.SPA_PLUGIN_DIR
        or "${config.services.pipewire.package}/lib/spa-0.2"));
  };
  # The kernel exposes capture first; stage1 installs the sole protected
  # module loader as an ExecStartPre drop-in. No independent PA writes.
  systemd.paths.ylp-mic-ready = {
    wantedBy = [ "multi-user.target" ];
    unitConfig.ConditionPathExists = [ "/proc/device-tree/ylp-audio16" "/run/ylp-usb-handoff" ];
    pathConfig.PathExistsGlob = "/dev/snd/pcmC*D2c";
  };
  systemd.services.ylp-mic-ready = {
    description = "Wait for the YLP capture card";
    wants = [ "ylp-speakers.service" ];
    after = [ "systemd-udev-trigger.service" ];
    path = [ pkgs.coreutils ];
    serviceConfig = { Type = "oneshot"; RemainAfterExit = true; TimeoutStartSec = "infinity"; };
    script = builtins.readFile (board + "/readiness/mic-ready.sh");
  };
  systemd.services.ylp-speakers = {
    description = "YLP-W00 protected ALSA output";
    after = [ "systemd-udev-trigger.service" "ylp-mic-ready.service" ];
    unitConfig.ConditionPathExists = [
      "/proc/device-tree/ylp-audio16"
      "/run/ylp-mic-ready"
      "/run/slot192/20-slot192.conf"
      "/run/systemd/system/ylp-speakers.service.d/20-slot192.conf"
    ];
    serviceConfig = { Type = "oneshot"; RemainAfterExit = true; Restart = "no"; };
    script = ''
      set -eu
      test "$(cat /sys/module/ylp_pcm40/version)" = slot192
      test -e /proc/asound/YLPW00Mic1/pcm2c/sub0/status
      test "$(cat ${pcm40}/armed)" = 0
      test -e /proc/asound/YLPSpk40/pcm0p/sub0/status
      test "$(cat ${pcm40}/failed)" = N
      echo 1 > ${pcm40}/armed
      if ! test "$(cat ${pcm40}/armed)" = 1 || ! test "$(cat ${pcm40}/failed)" = N; then
        echo 0 > ${pcm40}/armed
        exit 1
      fi
    '';
    preStop = ''
      set -eu
      echo 0 > ${pcm40}/armed
      test "$(cat ${pcm40}/armed)" = 0
      test "$(cat ${pcm40}/failed)" = N
    '';
  };
}
