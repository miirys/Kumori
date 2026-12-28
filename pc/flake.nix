{
  description = "Kumori for the desktop";
  inputs.nixpkgs.url = "https://channels.nixos.org/nixos-unstable/nixexprs.tar.xz";
  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      each = f: nixpkgs.lib.genAttrs systems (s: f nixpkgs.legacyPackages.${s});
    in {
      packages = each (pkgs: rec {
        kumori = pkgs.callPackage ./packaging/package.nix { commit = self.shortRev or ""; };
        default = kumori;
        account = pkgs.callPackage ./packaging/account.nix { };
      });
      overlays.default = final: _: { kumori = final.callPackage ./packaging/package.nix { commit = self.shortRev or ""; }; };
      nixosModules.default = import ./packaging/nixos.nix self;
      homeModules.default = import ./packaging/home.nix self;
      devShells = each (pkgs: {
        default = pkgs.mkShell {
          inputsFrom = [ self.packages.${pkgs.stdenv.hostPlatform.system}.default ];
          packages = [ pkgs.ccache ];
        };
      });
    };
}
