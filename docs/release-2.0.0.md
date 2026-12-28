Kumori 2.0 is the biggest update so far. Streams react faster, the menus are much smoother, and the Apple TV, Linux and Windows apps now share the same look and settings.

## Linux and Windows

**Playing**

- Mouse movement no longer waits when a packet gets lost on the way, so aiming stays even on a bad connection
- Dragging sliders and scrolling lists in a game follow your hand, and the mouse locks on sooner when a game takes over the camera
- Kumori tries several routes to the rig before a game starts and takes the fastest. If a route keeps losing packets, it can move to another
- No more advice to reconnect while a game is still loading or building its shaders

**Picture**

- Stream modes: Balanced, Cinematic, Competitive and Data Saver. You can also save your own settings as a profile
- HDR, when your display and the game support it
- Every DLSS preset. The stats show which ones the game you're playing really uses
- The detailed stats are down to the lines you need

**Everything else**

- Scrolling, tabs and settings are much smoother, also in a window and with a game still running
- A new Playtime page, by day and by game. Sign in to NVIDIA there to include what you played on your other devices
- Kumori fits in better on GNOME and other desktops, and errors tell you what to do next

## Apple TV

- The same stream modes, profiles and DLSS presets as on a computer
- Playtime by day, shorter stats and a highlight that glides through every list
- Lost packets are made up for sooner, and movement no longer waits for them
- If another device takes over your game, Kumori says so and lets you take it back

## Kumori Link

- Buttons go out the moment you press them, and a press that gets lost on Wi-Fi still reaches the game. Update Kumori on your Apple TV as well to get this
- A new screen, with a controller that moves along with yours
- It works on phones held upright too, and goes dark while you play

## Downloads

| For | File |
|---|---|
| Windows 10 and 11 | `Kumori-2.0.0-windows-setup.exe`, or `Kumori-2.0.0-windows-x64.zip` to run it without installing |
| Linux | `Kumori-2.0.0-linux-x86_64.flatpak` |
| NixOS | `nix run github:miirys/Kumori/v2.0.0`, or the module in the README |
| Apple TV | `Kumori-2.0.0-tvos-unsigned.ipa`, for tvOS 17 or newer. It has to be sideloaded |
| Kumori Link | `KumoriLink-2.0.0.apk`, for the Android box your controllers are connected to |

On Linux, run `flatpak install --user Kumori-2.0.0-linux-x86_64.flatpak`. If you'd rather have a coding agent set it up, give it `linux-setup-prompt.md`.

Windows asks about the unsigned file once: choose More info, then Run anyway.

## Not tested yet

- HDR on a real HDR display
- Native video on a real Windows PC
- Kumori Link 2.0 on a real Android box
