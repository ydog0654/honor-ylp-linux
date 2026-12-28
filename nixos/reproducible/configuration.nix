# SPDX-License-Identifier: GPL-2.0-only
# Keep personal changes here. Never put a password or password hash in Nix.
{ ... }:
{
  imports = [
    (import ./module.nix {
      board = ./board;
      settings = builtins.fromJSON (builtins.readFile ./settings.json);
    })
  ];
  # Add your own public NixOS options here; keep credentials out of Nix.
}
