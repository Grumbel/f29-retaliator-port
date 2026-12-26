# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
{
  description = "F-29 Retaliator - port of the Amiga game to Linux";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    flake-utils.url = "github:numtide/flake-utils";
  };

  outputs = { self, nixpkgs, flake-utils }:
    flake-utils.lib.eachSystem [ "x86_64-linux" "aarch64-linux" ] (system:
      let
        pkgs = nixpkgs.legacyPackages.${system};
        f29-retaliator = pkgs.stdenv.mkDerivation {
          pname = "f29-retaliator";
          version = "0.1.0";
          src = self;
          nativeBuildInputs = [ pkgs.cmake pkgs.pkg-config ];
          nativeCheckInputs = [ pkgs.python3 ];
          buildInputs = [ pkgs.sdl3 pkgs.zlib ];
          doCheck = true;
          meta = {
            mainProgram = "f29-retaliator";
            description = "Port of the Amiga game F-29 Retaliator";
            license = pkgs.lib.licenses.gpl3Plus;
            platforms = pkgs.lib.platforms.linux;
          };
        };
      in {
        packages.default = f29-retaliator;
        checks.build = f29-retaliator;
        devShells.default = pkgs.mkShell {
          inputsFrom = [ f29-retaliator ];
          packages = [ (pkgs.python3.withPackages (p: [ p.capstone ])) ];
        };
      });
}
