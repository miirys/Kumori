## Files

- `Kumori-1.5.0-windows-setup.exe`: Windows 10 and 11
- `Kumori-1.5.0-windows-x64.zip`: the same without an installer. Unpack it and run `kumori.exe`
- `Kumori-1.5.0-linux-x86_64.flatpak`: Linux. `flatpak install --user Kumori-1.5.0-linux-x86_64.flatpak`
- `linux-setup-prompt.md`: paste it into a coding agent to have Kumori installed on Linux
- `Kumori-1.5.0-tvos-unsigned.ipa`: Apple TV, tvOS 17 or newer. It has to be sideloaded
- `KumoriLink-0.3.2.apk`: the Android box that relays controllers to the Apple TV

NixOS: `nix run "github:miirys/Kumori/v1.5.0?dir=pc"`. The README has the module.

Windows asks about the unsigned file once: More info, then Run anyway.

## Windows and Linux

New app. It replaces the old desktop app and has the same screens as Apple TV.

- Mouse, keyboard and up to four controllers with rumble
- Your own mouse pointer during a game, in the game's shape
- In-game menu for resolution, frame rate, bitrate and NVIDIA Reflex
- Hardware video decoding, also on older Intel processors without a separate graphics card
- Games left running can be resumed

@APPLE@
