Kumori 2.1 adds free plan support, game store linking and controller tests.

## Linux and Windows

**Playing**

- Games start on the free plan, ads included. Settings your plan doesn't have say so
- Mouse mode shows its pointer over launchers and works from any connected controller. There's a switch for it in the stream menu too
- The loading screen turns into the game in one movement
- The detailed stats have all their numbers back, with the rig's name on top and a frame time graph
- You can set idle sessions to end after 5 minutes

**Library**

- Link your game stores in Settings and see which ones are connected
- Filter the Library and Search by store, genre and more
- Home shows featured games until you've played something

**Controllers**

- Test sticks, triggers and buttons without moving through menus. Hold B on an Xbox controller or Circle on a PlayStation controller to finish
- Test either vibration motor or both together. Choose the strength and run a short or continuous test
- Turn menu haptics on or off in Controllers

**Everything else**

- The layout and scale stay the same at any window size
- Kumori uses less memory
- While you play, Kumori runs a local helper named after the game for Discord to detect. This is on by default. You can turn it off in Settings under Account → Discord
- Alerts, switches, glass edges and the way a game opens have been redone
- Your plan is shown under your name, and the Playtime page no longer gets stuck

## Apple TV

- Nothing new in the app itself this time, it only carries the new version number

## Downloads

| For | File |
|---|---|
| Windows 10 and 11 | `Kumori-2.1.0-windows-setup.exe`, or `Kumori-2.1.0-windows-x64.zip` to run it without installing |
| Linux | `Kumori-2.1.0-linux-x86_64.flatpak` |
| NixOS | `nix run github:miirys/Kumori/v2.1.0`, or the module in the README |
| Apple TV | `Kumori-2.1.0-tvos-unsigned.ipa`, for tvOS 17 or newer. It has to be sideloaded |

On Linux, run `flatpak install --user Kumori-2.1.0-linux-x86_64.flatpak`. If you'd rather have a coding agent set it up, give it `linux-setup-prompt.md`.

Windows asks about the unsigned file once: choose More info, then Run anyway.
