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
  };

  config = lib.mkIf cfg.enable { home.packages = [ cfg.package ]; };
}
