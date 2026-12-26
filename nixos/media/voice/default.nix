# SPDX-License-Identifier: GPL-2.0-only
# Build the three-channel engine as a shared library for the LADSPA host.
{ stdenv, pffft, rnnoise }:
assert rnnoise.version == "0.2";
stdenv.mkDerivation {
  pname = "ylp-voice-library";
  version = "3";
  src = ./.;
  buildInputs = [ pffft rnnoise ];
  buildPhase = ''
    runHook preBuild
    $CC -std=c11 -Wall -Wextra -Werror -O2 -fPIC -shared \
      -o libylp-voice.so voice.c level.c spectral.c \
      -Wl,-z,defs,--exclude-libs,libpffft.a -lpffft -lrnnoise -lm
    runHook postBuild
  '';
  installPhase = ''
    runHook preInstall
    install -Dm755 libylp-voice.so "$out/lib/libylp-voice.so"
    install -Dm644 ylp-voice.h "$out/include/ylp-voice.h"
    install -Dm644 ${pffft}/include/pffft/pffft.h "$out/share/licenses/ylp-voice/pffft.h"
    runHook postInstall
  '';
}
