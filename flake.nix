# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
{
  description = "f29rx - port of the Amiga game F-29 Retaliator";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    flake-utils.url = "github:numtide/flake-utils";
  };

  outputs = { self, nixpkgs, flake-utils }:
    flake-utils.lib.eachSystem [ "x86_64-linux" "aarch64-linux" ] (system:
      let
        pkgs = nixpkgs.legacyPackages.${system};
        lib = pkgs.lib;
        # VERSION is the only place the version is written. A -dev version
        # gains .<revCount>+g<shortRev> (revCount or 0 when the clone is shallow).
        versionBase = lib.fileContents ./VERSION;
        gitRev = self.shortRev or self.dirtyShortRev or "dirty";
        version =
          if lib.hasInfix "-dev" versionBase
          then "${versionBase}.${toString (self.revCount or 0)}+g${gitRev}"
          else versionBase;
        vrRuntimeLibs = with pkgs; [ libuuid libglvnd vulkan-loader ];
        zlibSrc = pkgs.srcOnly pkgs.zlib;
        win = import ./nix/windows.nix { inherit pkgs version; source = self; };
        wasm = import ./nix/wasm.nix {
          inherit pkgs version zlibSrc;
          source = self;
          sdlSrc = pkgs.sdl3.src;
          sdlVersion = pkgs.sdl3.version;
        };
        r36s = import ./nix/r36s.nix { inherit pkgs version; source = self; };
        site = import ./nix/site.nix {
          inherit pkgs self version;
          packages = {
            f29rx-win64-zip = win.win64Zip;
            f29rx-r36s-portmaster-zip = r36s.portmasterZip;
            f29rx-wasm = wasm.f29rxWasm;
          };
        };
        launcher = import ./nix/launcher.nix { inherit pkgs; game = "f29rx"; };
        f29rx = pkgs.stdenv.mkDerivation {
          pname = "f29rx";
          inherit version;
          src = self;
          nativeBuildInputs = [ pkgs.cmake pkgs.pkg-config ];
          nativeCheckInputs = [ pkgs.python3 ];
          buildInputs = [ pkgs.sdl3 pkgs.zlib pkgs.openxr-loader ];
          cmakeFlags = [ "-DPROJECT_VERSION_FULL=${version}" ];
          doCheck = true;
          postInstall = launcher.install;
          # --vr with SteamVR: its runtime loads these by name and does not
          # know the store (src/vr.cpp loads them first).
          postFixup = ''
            patchelf --add-rpath ${lib.makeLibraryPath vrRuntimeLibs} $out/bin/f29rx
          '';
          meta = {
            mainProgram = "f29rx";
            description = "Port of the Amiga game F-29 Retaliator";
            license = lib.licenses.gpl3Plus;
            platforms = lib.platforms.linux;
          };
        };
        packages = {
          default = f29rx;
          inherit f29rx;
          f29rx-win64 = win.win64;
          f29rx-win64-zip = win.win64Zip;
          sdl3-wasm = wasm.sdl3Wasm;
          f29rx-wasm = wasm.f29rxWasm;
          arkos-sysroot = r36s.sysroot;
          sdl3-r36s = r36s.sdl3;
          f29rx-r36s = r36s.r36s;
          f29rx-r36s-portmaster = r36s.portmaster;
          f29rx-r36s-portmaster-zip = r36s.portmasterZip;
        } // site.packages;
        dev = import ./nix/dev-commands.nix {
          inherit pkgs;
          game = "f29rx";
          libraries = vrRuntimeLibs;
        };
        f29rxPackages = lib.filterAttrs (name: _: lib.hasPrefix "f29rx" name) packages;
      in {
        inherit packages;
        apps = site.apps // {
          f29rx-wasm = wasm.serveApp;
          f29rx-win64 = win.win64App;
        };
        checks = f29rxPackages // import ./nix/checks.nix {
          inherit pkgs self version;
          programs = { f29rx = f29rx; };
        };
        devShells.default = pkgs.mkShell {
          inputsFrom = [ f29rx ];
          packages = dev.packages ++ [ (pkgs.python3.withPackages (p: [ p.capstone ])) ];
          inherit (dev) shellHook;
        };
      });
}
