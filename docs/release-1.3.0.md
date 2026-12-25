Apple TV only. Android, Windows and Linux stay on 1.2.1.

## Files

- `Kumori-1.3.0-tvos-unsigned.ipa` for Apple TV (tvOS 17 or newer), build 10300

Nothing here is signed. The Apple TV build has to be sideloaded.

## New

- Live stats show the frame rate, the TV's refresh rate and dropped frames, and say why when the frame rate stays low
- The in-game menu shows the hours you have left this month
- Sessions without input end after 15, 30 or 60 minutes, or never. You get a warning 2 minutes before
- A Debug page checks your TV and cables for 120 Hz and HDR, and can save a log to open on your phone
- A local API on port 8090. It is read only, stays on your network and never returns sign-in details
- The Controllers page in Settings lists every connected controller and shows its buttons and sticks live
- Kumori Link: a controller plugged into an Android box can drive the Apple TV app and games
- New app icon and Top Shelf banner
- New black theme, a shorter Home banner, and a game page that opens out of its card

## Fixes

- If a game won't start at 120 fps, Kumori tries 60 fps before it lowers the resolution
- Slow servers get more than 12 seconds to start a game
- When a game fails to start, the error screen says how far it got and can try again at 1080p and 60 fps
- Pressing Play no longer crashes the app on some Apple TVs, as it did in 1.2.1
- Sound comes back after an interruption
- Controllers work in the menus again after a stream ends, and sticks reach all the way left
- Holding Menu opens the in-game menu without also pressing Start in the game
- Text in the in-game menu, notices and Settings no longer runs out of place

## Not tested

Only some of the stream and controller fixes have been tried on a real Apple TV with a GeForce NOW session.
