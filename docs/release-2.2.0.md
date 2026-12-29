Kumori 2.2 connects to your rig by the fastest route it finds, redoes the Playtime page and keeps artwork sharp while it moves.

## Linux and Windows

**Playing**

- Before a game starts, Kumori has the rig time several routes to it and connects by the fastest
- Each picture is shown sooner when the game keeps your display's rate, and controllers no longer wait for a lost packet
- Detailed stats open from the line into a card with your rig's name. They now show local delay, decoding time, jitter and lost packets, and the line says the codec and whether HDR is on
- A message under the stats says when your connection is bad
- The in-game menu changes tabs without doubled or cut words, also when you turn back halfway
- When a stream stops, Try in Safe Mode starts it again at 1080p and 60 fps
- The question before ending a game has more room
- Kumori no longer closes itself when a rig can't be reached

**Library**

- Covers stay sharp while you scroll, change tabs or open a game
- Opening a game carries its picture, name and buttons over to its page, and back again. Logos turn into the game's name on the way
- Dropdowns run out of their button like a drop and close back into its middle
- Filters and sorting sit level with the Library's title
- On a game's page, the store and its button change together

**Playtime**

- The page is new. This month's hours and what is left of them are at the top, over a bar
- By Day shows a week at a time. Pick a day to see its games, and a game to see its sessions
- By Game lists what you played most first
- On Linux, sign in to NVIDIA there to see the games you played on your other devices. The page says so when the helper for it is missing
- The sign-in no longer closes Kumori when you leave it halfway, and says what went wrong
- That helper changed too, so update it as well: rebuild your system on NixOS, or run `pc/account/install.sh` again elsewhere

**Everything else**

- The Library is there sooner after a start
- Changing a setting or a switch no longer holds up the picture
- The controller test shows sticks, triggers and buttons as they move
- After you link a store, the browser ends on NVIDIA's own closing page
- Home keeps game artwork visible while switching to full screen

## Apple TV

- Before a game starts, the rig times several routes to your Apple TV too, and the game uses the fastest
- Sticks no longer wait for a lost packet
- The Playtime page is new: this month's hours at the top, then your games by day or by game in one list that stays in its place

## Downloads

| For | File |
|---|---|
| Windows 10 and 11 | `Kumori-2.2.0-windows-setup.exe`, or `Kumori-2.2.0-windows-x64.zip` to run it without installing |
| Linux | `Kumori-2.2.0-linux-x86_64.flatpak` |
| NixOS | `nix run github:miirys/Kumori/v2.2.0`, or the module in the README |
| Apple TV | `Kumori-2.2.0-tvos-unsigned.ipa`, for tvOS 17 or newer. It has to be sideloaded |
| Kumori Link | `KumoriLink-2.0.0.apk`, for the Android box your controllers are connected to |

On Linux, run `flatpak install --user Kumori-2.2.0-linux-x86_64.flatpak`. If you'd rather have a coding agent set it up, give it `linux-setup-prompt.md`.

Windows asks about the unsigned file once: choose More info, then Run anyway.
