## Files

- `Kumori-1.7.0-windows-setup.exe`: Windows 10 and 11
- `Kumori-1.7.0-windows-x64.zip`: the same without an installer. Unpack it and run `kumori.exe`
- `Kumori-1.7.0-linux-x86_64.flatpak`: Linux. `flatpak install --user Kumori-1.7.0-linux-x86_64.flatpak`
- `linux-setup-prompt.md`: paste it into a coding agent to have Kumori installed on Linux
- `Kumori-1.7.0-tvos-unsigned.ipa`: Apple TV, tvOS 17 or newer. It has to be sideloaded
- `KumoriLink-0.3.3.apk`: the Android box that relays controllers to the Apple TV

NixOS: `nix run github:miirys/Kumori/v1.7.0`. The README has the module.

Windows asks about the unsigned file once: More info, then Run anyway.

## Linux and Windows

- A new look: liquid glass, wide tiles with each game's own logo, a background that follows the game you're looking at, and a new opening
- Overlay, a new tab in the menu while you play: the game steps back into a frame and you set filters beside it, from Sharpen and Details to Color and Night Mode. Keep profiles, export one as text and import it in someone else's Kumori
- Save Game Settings keeps the graphics changes you make in a game for next time. Turn it off to start from NVIDIA's settings each time, which helps on a shared account
- The stats are one list you can read, with your rig by its usual name
- Settings are sorted again, with your playtime and account at the foot
- A controller reaches everything, with letters on screen to type with, and the shoulder buttons change tabs
- The video keeps up better: less delay, fewer uneven frames, cleaner colour edges and 10-bit colour where your screen has it

## Apple TV

- The same new look, sized for a TV across the room: wide tiles with each game's own logo, a background that follows the game, a new opening and calmer settings
- The menu while you play has six pages: Game, Stream, Sound, Stats, Controls and Overlay. The shoulder buttons turn them and Back steps back
- Overlay filters and profiles work as on a PC. Export shows a code for your phone to scan, and the text goes between the two
- Save Game Settings, as on a PC. The stats show your bitrate and rig, in the corner you choose
- Controllers can vibrate at full or half strength, or not at all

## Not tested yet

- Native video on Windows
- The new Apple TV screens and filters on a real Apple TV. They ran in the simulator
