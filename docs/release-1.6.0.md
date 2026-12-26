## Files

- `Kumori-1.6.0-windows-setup.exe`: Windows 10 and 11
- `Kumori-1.6.0-windows-x64.zip`: the same without an installer. Unpack it and run `kumori.exe`
- `Kumori-1.6.0-linux-x86_64.flatpak`: Linux. `flatpak install --user Kumori-1.6.0-linux-x86_64.flatpak`
- `linux-setup-prompt.md`: paste it into a coding agent to have Kumori installed on Linux
- `Kumori-1.6.0-tvos-unsigned.ipa`: Apple TV, tvOS 17 or newer. It has to be sideloaded
- `KumoriLink-0.3.3.apk`: the Android box that relays controllers to the Apple TV

NixOS: `nix run "github:miirys/Kumori/v1.6.0?dir=pc"`. The README has the module.

Windows asks about the unsigned file once: More info, then Run anyway.

## Linux and Windows

- Native video now plays on Linux, seen at 1440p with 120 fps set. Before, Kumori always had to switch to WebRTC
- Your own mouse pointer on native streams too, in the game's shape
- The pointer stays up when a launcher hides it for a moment
- WebRTC streams look sharper
- Shows the game you're playing on Discord. You can turn it off in Settings, Account
- The first scroll on a page no longer jumps, cards react to the mouse at once, and tabs open without a stall
- Closing Kumori leaves your game running. Only End Game ends it
- No more low frame rate notice in a game's first 10 minutes
- Kumori no longer crashes when you close it while something is still moving

## Apple TV 1.6.0

- Native video can use one connection, the way that works on Linux. If a server sends no picture one way, Kumori tries the other
- No more low frame rate notice in a game's first 10 minutes
- The last game in a row no longer opens past the edge of the screen

## Kumori Link 0.3.3

- Looks for the 8BitDo dongle the way earlier versions did, and asks for USB permission itself when the box doesn't

## Not tested yet

- Native video on Windows
- Native video over one connection on Apple TV, and resuming or ending a game there
- On native streams, pointers that a game draws itself
- The game on a real Discord profile. Games that Discord doesn't list aren't shown. With the Flatpak, a Discord installed outside Flatpak has to be open before Kumori
- Kumori Link 0.3.3 with a real 8BitDo dongle
- Controllers plugged into a Linux or Windows computer
