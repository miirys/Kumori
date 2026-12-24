{
  description = "Kumori for the desktop";
  inputs.nixpkgs.url = "https://channels.nixos.org/nixos-unstable/nixexprs.tar.xz";
  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      each = f: nixpkgs.lib.genAttrs systems (s: f nixpkgs.legacyPackages.${s});
    in {
      devShells = each (pkgs: {
        default = pkgs.mkShell {
          nativeBuildInputs = with pkgs; [ cmake ninja pkg-config qt6.wrapQtAppsHook qt6.qtshadertools wayland-scanner ccache ];
          buildInputs = with pkgs; [
            qt6.qtbase qt6.qtdeclarative qt6.qtsvg qt6.qtwebsockets qt6.qtwayland qt6Packages.qtkeychain qt6Packages.qcoro
            ffmpeg.dev sdl3 libdatachannel usrsctp srtp openssl libopus qrencode vulkan-headers
            wayland wayland-protocols libxkbcommon libva libdrm libGL libx11 libxi libxcursor libxfixes libxcb nv-codec-headers-12
          ];
        };
      });
    };
}
