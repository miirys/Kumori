Kumori 2.2.1 connects to your rig the way 2.0 did and keeps the picture steady behind glass.

## Linux and Windows

- Connecting works as it did in 2.0. The route timing that came with 2.2 made the ping worse, so it is gone
- Reconnecting waits until the old connection is properly closed, and looks for the routes again when they have changed
- The picture behind menus, popups and stats no longer shakes and flickers as it moves
- The stats turn into one another from anywhere, however fast you press Ctrl+N
- The question before ending a game looks the way it did before 2.2. End Game now shows in red letters with a light moving over them

## Apple TV

- Connecting works as it did before 2.2 here too

## Downloads

| For | File |
|---|---|
| Windows 10 and 11 | `Kumori-2.2.1-windows-setup.exe`, or `Kumori-2.2.1-windows-x64.zip` to run it without installing |
| Linux | `Kumori-2.2.1-linux-x86_64.flatpak` |
| NixOS | `nix run github:miirys/Kumori/v2.2.1`, or the module in the README |
| Apple TV | `Kumori-2.2.1-tvos-unsigned.ipa`, for tvOS 17 or newer. It has to be sideloaded |
| Kumori Link | `KumoriLink-2.0.0.apk`, for the Android box your controllers are connected to |

On Linux, run `flatpak install --user Kumori-2.2.1-linux-x86_64.flatpak`. If you'd rather have a coding agent set it up, give it `linux-setup-prompt.md`.

Windows asks about the unsigned file once: choose More info, then Run anyway.
