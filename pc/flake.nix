{
  description = "Kumori for the desktop";
  inputs.nixpkgs.url = "https://channels.nixos.org/nixos-unstable/nixexprs.tar.xz";
  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      each = f: nixpkgs.lib.genAttrs systems (s: f nixpkgs.legacyPackages.${s});
      # Built with its own small ICE library, not GNOME's, so no second event loop comes along.
      webrtc = pkgs: pkgs.libdatachannel.overrideAttrs (old: {
        cmakeFlags = builtins.filter (f: f != "-DUSE_NICE=ON") old.cmakeFlags;
        buildInputs = builtins.filter (p: (p.pname or "") != "libnice") old.buildInputs ++ [ pkgs.libjuice ];
      });
    in {
      devShells = each (pkgs: {
        default = pkgs.mkShell {
          nativeBuildInputs = with pkgs; [ cmake ninja pkg-config qt6.wrapQtAppsHook qt6.qtshadertools wayland-scanner ccache ];
          buildInputs = with pkgs; [
            qt6.qtbase qt6.qtdeclarative qt6.qtsvg qt6.qtimageformats qt6.qtwebsockets qt6.qtwayland qt6Packages.qtkeychain qt6Packages.qcoro
            ffmpeg.dev sdl3 (webrtc pkgs) usrsctp srtp openssl libopus qrencode vulkan-headers
            wayland wayland-protocols libxkbcommon libva libdrm libGL libx11 libxi libxcursor libxfixes libxcb nv-codec-headers-12
          ];
        };
      });
    };
}
