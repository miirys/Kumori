self:
{ config, lib, pkgs, ... }:

let
  cfg = config.programs.kumori;
in
{
  options.programs.kumori = {
    enable = lib.mkEnableOption "Kumori, an unofficial GeForce NOW client";
    package = lib.mkOption {
      type = lib.types.package;
      default = self.packages.${pkgs.stdenv.hostPlatform.system}.default;
      defaultText = lib.literalExpression "kumori.packages.\${system}.default";
      description = "The Kumori package to use.";
    };
    accountPlaytime = lib.mkEnableOption "" // {
      description = ''
        Whether Settings, Playtime can also show what was played on other devices. It is read from
        NVIDIA's own page after a sign-in there, which takes a web engine of some hundred megabytes.
      '';
    };
  };

  config = lib.mkIf cfg.enable {
    home.packages = [ cfg.package ];
    dbus.packages = lib.optional cfg.accountPlaytime self.packages.${pkgs.stdenv.hostPlatform.system}.account;
  };
}
