Apple TV and Kumori Link. The Android TV app is no longer developed and stays on 1.2.1; Windows and Linux stay on 1.2.1 too.

## Files

- `Kumori-1.4.0-tvos-unsigned.ipa` for Apple TV (tvOS 17 or newer), build 10400
- `KumoriLink-0.3.0.apk` for the Android box that relays controllers to the Apple TV

Nothing here is signed. The Apple TV build has to be sideloaded.

## New

- Controllers rumble with the game on streams above 1080p or 60 fps, including controllers on Kumori Link
- A Playtime page in Settings shows how much of the month you've used, every session on your account from any device, and your hours in each game
- Screenshots on a game page open in full 4K, and left and right move between them
- A game's page opens out of its tile and shrinks back into it, and you can turn back halfway
- The stream settings and the in-game menu use Liquid Glass buttons on tvOS 26

## Better picture and smoother screens

- Full-screen game art loads in 4K. It was 1440p before
- Settings runs at the full frame rate
- Large libraries scroll more smoothly
- Streams above 1080p or 60 fps no longer build up a frame or two of delay
- After a 120 fps stream, the TV goes back to the mode it was in, including HDR

## Fixes

- Hours played and the last time you played now show up for each game
- Time left this month no longer reads "1 hours", and says "None" when it has run out
- The idle warning's hourglass stays still with Reduce Motion on
- Controllers that reconnect during a game work again
- Play and Resume no longer restart a stream that is already running
- Backing out while a stream is starting no longer leaves a black screen
- End Game is readable when focused
- Bad data from the network can no longer crash the app through Kumori Link

## Kumori Link 0.3.0

- Controllers rumble with the game, with both motors on Android 12 and newer when the controller has two
- Wi-Fi stays awake while you play, so button presses arrive sooner
- A USB controller plugged in after another was unplugged is no longer mistaken for the first one
- Kumori Link stops completely when you close it

## Not tested

Rumble, returning to HDR and the play history haven't been tried on a real Apple TV with a GeForce NOW session. Streams at 1080p and 60 fps or below don't have rumble yet.
