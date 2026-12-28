# The same flake as pc/, so that `nix run github:miirys/Kumori` works without naming the folder.
{
  description = "Kumori for the desktop";
  inputs.nixpkgs.url = "https://channels.nixos.org/nixos-unstable/nixexprs.tar.xz";
  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      each = f: nixpkgs.lib.genAttrs systems (s: f nixpkgs.legacyPackages.${s});
    in {
      packages = each (pkgs: rec {
        kumori = pkgs.callPackage ./pc/packaging/package.nix { commit = self.shortRev or ""; };
        default = kumori;
        account = pkgs.callPackage ./pc/packaging/account.nix { };
      });
      overlays.default = final: _: { kumori = final.callPackage ./pc/packaging/package.nix { commit = self.shortRev or ""; }; };
      nixosModules.default = import ./pc/packaging/nixos.nix self;
      homeModules.default = import ./pc/packaging/home.nix self;
      devShells = each (pkgs: {
        default = pkgs.mkShell {
          inputsFrom = [ self.packages.${pkgs.stdenv.hostPlatform.system}.default ];
          packages = [ pkgs.ccache ];
        };
      });
    };
}
