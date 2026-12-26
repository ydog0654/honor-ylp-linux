# SPDX-License-Identifier: LGPL-2.1-or-later
let
  source = "alsa_input.ylp_w00.mic3";
  channels = [ "AUX0" "AUX1" "AUX2" ];
in {
  "context.modules" = [{
    name = "libpipewire-module-filter-chain";
    flags = [ "nofail" ];
    args = {
      "node.description" = "YLP-W00 Internal Microphone Array (Voice)";
      "media.name" = "YLP-W00 Three-Mic Voice";
      "audio.rate" = 48000;
      "filter.graph" = {
        nodes = [{
          type = "ladspa";
          name = "voice";
          plugin = "ylp_voice";
          label = "ylp_voice";
        }];
        inputs = map (channel: "voice:" + channel) channels;
        outputs = [ "voice:MONO" ];
      };
      # A passive link may exist while idle. Only a recording client
      # downstream can start the array, and it must never follow a USB mic.
      "capture.props" = {
        "node.name" = "ylp.mic3.capture";
        "node.passive" = true;
        "node.dont-move" = true;
        "node.dont-fallback" = true;
        "node.linger" = true;
        "target.object" = source;
        "stream.dont-remix" = true;
        "audio.channels" = 3;
        "audio.position" = channels;
      };
      # WirePlumber inserts this source for the default and saved physical
      # microphone selections. Other sources retain their own routing.
      "playback.props" = {
        "node.name" = "ylp.mic3.enhanced";
        "media.class" = "Audio/Source";
        "filter.smart" = true;
        "filter.smart.target" = { "node.name" = source; };
        "audio.channels" = 1;
        "audio.position" = [ "MONO" ];
        "session.suspend-timeout-seconds" = 0.25;
      };
    };
  }];
}
