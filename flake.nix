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
        lib = pkgs.lib;
        vrRuntimeLibs = with pkgs; [ libuuid libglvnd vulkan-loader ];
        f29-retaliator = pkgs.stdenv.mkDerivation {
          pname = "f29-retaliator";
          version = "0.1.0";
          src = self;
          nativeBuildInputs = [ pkgs.cmake pkgs.pkg-config ];
          nativeCheckInputs = [ pkgs.python3 ];
          buildInputs = [ pkgs.sdl3 pkgs.zlib pkgs.openxr-loader ];
          doCheck = true;
          # --vr with SteamVR: its runtime loads these by name and does not
          # know the store (src/vr.cpp loads them first).
          postFixup = ''
            patchelf --add-rpath ${lib.makeLibraryPath vrRuntimeLibs} $out/bin/f29-retaliator
          '';
          meta = {
            mainProgram = "f29-retaliator";
            description = "Port of the Amiga game F-29 Retaliator";
            license = lib.licenses.gpl3Plus;
            platforms = lib.platforms.linux;
          };
        };
      in {
        packages.default = f29-retaliator;
        checks.build = f29-retaliator;
        devShells.default = pkgs.mkShell {
          inputsFrom = [ f29-retaliator ];
          packages = [ (pkgs.python3.withPackages (p: [ p.capstone ])) ];
          shellHook = ''
            export LD_LIBRARY_PATH=${lib.makeLibraryPath vrRuntimeLibs}''${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
          '';
        };
      });
}
