# SPDX-License-Identifier: GPL-2.0-only
let
  pkgs = import (import ../../shell.nix).nixpkgsSource {};
in pkgs.mkShell {
  packages = with pkgs; [ python3 erofs-utils _7zz ];
}
