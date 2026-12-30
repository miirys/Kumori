Kumori 2.2.3 smooths out the End Game button and the stats on Linux and Windows.

## Linux and Windows

- The End Game button rises under the pointer like Cancel beside it, and its red is calmer
- Pressing Ctrl+N again while the detailed stats close no longer pulls them back. They go on closing while the next ones come in

Apple TV works as in 2.2.2.

## Downloads

| For | File |
|---|---|
| Windows 10 and 11 | `Kumori-2.2.3-windows-setup.exe`, or `Kumori-2.2.3-windows-x64.zip` to run it without installing |
| Linux | `Kumori-2.2.3-linux-x86_64.flatpak` |
| NixOS | `nix run github:miirys/Kumori/v2.2.3`, or the module in the README |
| Apple TV | `Kumori-2.2.3-tvos-unsigned.ipa`, for tvOS 17 or newer. It has to be sideloaded |
| Kumori Link | `KumoriLink-2.0.0.apk`, for the Android box your controllers are connected to |

On Linux, run `flatpak install --user Kumori-2.2.3-linux-x86_64.flatpak`. If you'd rather have a coding agent set it up, give it `linux-setup-prompt.md`.

Windows asks about the unsigned file once: choose More info, then Run anyway.
