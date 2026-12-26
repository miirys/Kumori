Install Kumori on this Linux computer and make sure that it starts. Kumori is a GeForce NOW app: https://github.com/miirys/Kumori. Work through this in order, tell me what you are about to do before any `sudo`, and don't change anything that isn't needed for it.

1. Read `/etc/os-release`, the processor type (`uname -m`), the desktop session (Wayland or X11) and the graphics card (`lspci -k`).

2. On NixOS:
   - Add the flake input `github:miirys/Kumori/v1.6.0?dir=pc` to my system flake, import `inputs.kumori.nixosModules.default`, and set `programs.kumori.enable = true;`. Check it with `nixos-rebuild build` before you switch.
   - If my system doesn't use flakes, run `nix --extra-experimental-features "nix-command flakes" profile install "github:miirys/Kumori/v1.6.0?dir=pc"` instead, and make sure `hardware.graphics.enable = true;` is set.
   - Skip to step 5.

3. On any other distribution, use the Flatpak. It is for x86_64 only; stop and tell me if this computer is something else.
   - Install `flatpak` with the distribution's own package manager if it is missing.
   - `flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo`
   - `curl -fLO https://github.com/miirys/Kumori/releases/download/v1.6.0/Kumori-1.6.0-linux-x86_64.flatpak`
   - `flatpak install --user -y ./Kumori-1.6.0-linux-x86_64.flatpak`

4. Give it hardware video decoding:
   - NVIDIA: the proprietary driver has to be installed. Then run `flatpak update --user`, so that Flatpak fetches the matching `org.freedesktop.Platform.GL.nvidia` extension.
   - Intel: check that `flatpak list --user --runtime` has `org.freedesktop.Platform.VAAPI.Intel`, and install the version that fits the runtime if it doesn't.
   - AMD needs nothing more.

5. Start it apart from your own shell, so that it stays open when your command or terminal ends: `setsid -f flatpak run app.kumori.Kumori > /tmp/kumori-start.log 2>&1`, or the same with `kumori` on NixOS. Look at that file after a few seconds. A window with the sign-in page means that it works. Leave it open and never stop it yourself, because I may already be using it. Leave the sign-in to me, and never ask me for my password or a code.

6. If a controller is connected but not seen, install the distribution's `game-devices-udev` or `steam-devices` package and have me plug it in again.

If a step fails, show me the exact error and what you suggest, instead of working around it by turning off security features. At the end, tell me in a few lines what you installed, how to start it, and how to remove it.
