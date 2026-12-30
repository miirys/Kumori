Kumori 2.2.2 gives Apple TV a new question before a game ends, and calms the End Game button on Linux and Windows.

## Apple TV

- When you end a game from the menu, the picture steps back like it does for the Overlay settings, and the question comes up under it. Keep Playing goes straight back to the game

## Linux and Windows

- Under the pointer, the End Game button's words fade to a plain red. No light passes over them any more

## Downloads

| For | File |
|---|---|
| Windows 10 and 11 | `Kumori-2.2.2-windows-setup.exe`, or `Kumori-2.2.2-windows-x64.zip` to run it without installing |
| Linux | `Kumori-2.2.2-linux-x86_64.flatpak` |
| NixOS | `nix run github:miirys/Kumori/v2.2.2`, or the module in the README |
| Apple TV | `Kumori-2.2.2-tvos-unsigned.ipa`, for tvOS 17 or newer. It has to be sideloaded |
| Kumori Link | `KumoriLink-2.0.0.apk`, for the Android box your controllers are connected to |

On Linux, run `flatpak install --user Kumori-2.2.2-linux-x86_64.flatpak`. If you'd rather have a coding agent set it up, give it `linux-setup-prompt.md`.

Windows asks about the unsigned file once: choose More info, then Run anyway.
