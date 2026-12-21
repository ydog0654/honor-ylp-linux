let
  base = import ../shell.nix;
  pkgs = import base.nixpkgsSource {};
  cc = pkgs.pkgsCross.aarch64-multiplatform-musl.stdenv.cc;
in pkgs.mkShell {
  inputsFrom = [ base ];
  packages = with pkgs; [ gnutls libuuid swig xxd util-linux python3Packages.setuptools ];
  CROSS_COMPILE = "${cc}/bin/aarch64-unknown-linux-musl-";
  LC_ALL = "C.UTF-8";
}
