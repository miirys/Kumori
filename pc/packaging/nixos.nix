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
    environment.systemPackages = [ cfg.package ];
    services.dbus.packages = lib.optional cfg.accountPlaytime self.packages.${pkgs.stdenv.hostPlatform.system}.account;
    hardware.graphics = {
      enable = lib.mkDefault true;
      # Video decoding on Intel graphics: the first driver is for Broadwell and later, the second
      # for what came before. AMD's is part of Mesa and NVIDIA's part of its own driver.
      extraPackages = lib.optionals pkgs.stdenv.hostPlatform.isx86_64 [ pkgs.intel-media-driver pkgs.intel-vaapi-driver ];
    };
    # Lets the player at the computer use the motion, lights and touchpad of their controllers.
    services.udev.packages = [ pkgs.game-devices-udev-rules ];
    # Room for a burst of pictures at 4K and 120, so that none of it is dropped before it is read.
    boot.kernel.sysctl = {
      "net.core.rmem_max" = lib.mkDefault 8388608;
    };
  };
}
