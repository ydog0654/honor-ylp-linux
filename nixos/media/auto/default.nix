# SPDX-License-Identifier: LGPL-2.1-or-later
{ stdenv, pipewire, callPackage, voice ? callPackage ../voice {} }:
stdenv.mkDerivation {
  pname = "ylp-voice-filter";
  version = "1";
  dontUnpack = true;
  buildInputs = [ voice ];
  buildPhase = ''
    flags=(-std=c11 -O2 -Wall -Wextra -Werror -I${pipewire.src}/spa/plugins/filter-graph)
    $CC "''${flags[@]}" -fPIC -shared ${./voice-filter.c} \
      -o ylp_voice.so -lylp-voice -lm -Wl,-z,defs,-z,now
  '';
  doCheck = stdenv.buildPlatform.canExecute stdenv.hostPlatform;
  checkPhase = ''
    $CC "''${flags[@]}" ${./test-filter.c} -o test-filter -lylp-voice -ldl -lm
    ./test-filter
  '';
  installPhase = ''
    install -Dm755 ylp_voice.so "$out/lib/ladspa/ylp_voice.so"
  '';
}
