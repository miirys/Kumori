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

## Apple TV 1.5.0

- A game left running, or left by closing the app, can be resumed
- End Game asks every server, so a game no longer keeps running after you end it
- Starting a game after End Game no longer waits 30 seconds
- A dropped connection comes back in 4K or 120 fps instead of 1080p 60
- Buttons no longer get stuck down on 4K and 120 fps streams
- Playing with only the sticks counts as playing for the idle timer
- Cancel works at every step of starting a game
- Pages keep focus where you left it, and no longer jump or flash
- Libraries with more than 1,200 games show in full
- Bitrate has an Automatic choice
- Uses less memory

## Kumori Link 0.3.2

- Closing and opening the app no longer leaves the controller dead
- A box that restarts or changes address is found again
- Two Apple TVs no longer take the box from each other
- A waiting controller joins once one of four players leaves
- Mouse, keyboard and headset dongles are left to Android

## Not tested yet

- The Linux app, the Apple TV app and Kumori Link were tested without a real GeForce NOW session. The newest Windows fixes were too
- Resuming a game has not been tried on GeForce NOW's servers
- On Windows and Linux, video over the native route has not arrived from a real session so far. Kumori switches to WebRTC when it doesn't
