# 09. Performance: keeping it smooth

The standard is that browsing, focus moves and every animation are perfectly smooth at the display's full rate, on the slowest supported Apple TV, while a library of hundreds of games is loaded. Stutter while scrolling fast through tiles was reported and fixed several times; each cause is listed here so it does not come back.

## Rules

1. Do expensive work once, not per frame. Blurs, image decoding, sorting, shader compiling and layout of large lists belong at load time or on a background thread, with the result cached.
2. Nothing off screen does dynamic work. A tile that is not visible does not animate, fetch, decode or observe anything.
3. Nothing at rest redraws. Publish a value only when it changed. A view that watches a spring at rest, or a list that did not change, must not be redrawn.
4. Use the render server where possible. Core Animation animations run outside the app's main thread. A SwiftUI animation that runs forever steps every layer on the main thread every frame.
5. Run per frame code on the display link, and only while something moves. Stop the link when everything is at rest.
6. Measure on the device. The simulator is far faster than an Apple TV for some work and slower for other work. Use the stats and `/stats/history` for streams, and watch focus moves on a real TV for the interface.

## Specific fixes to keep

### Home and the shelves

- The ambient background frosts each picture once, at load, off the main thread: filled into 480 by 270, blurred with its edges held (radius 14), slightly more saturated (`TVAmbient`). Before, it blurred the art again on the GPU on every frame of every cross fade.
- The ambient drift is a Core Animation animation. As a SwiftUI animation it stepped every layer on the main thread sixty times a second, forever, behind every screen.
- The ambient picture changes only after focus has rested on a game for a moment, so flicking along a shelf does not strobe the screen or trigger a fetch per tile.
- A Home card fetches and decodes its wide picture only after it has been focused (or held open) once. A card that has only ever rested as a poster keeps one picture, not two. This was most of what scrolling quickly through Library used to decode.
- Until the wide picture is decoded, the poster stays over it, so a card never fades to black.
- Rows do not redraw on every focus move. Where each card sits is written as they lay out, without triggering a redraw.
- The library is sorted once when it changes (`AppModel.libraryAToZ`), not on every redraw. The same goes for the recently played row, the featured game and the play history's totals.
- Home's shelves are in a `LazyVStack` under the hero. In a plain `VStack` every shelf built its cards and decoded their pictures before the first frame.
- The ambient drift and the Settings light stop while a game's page fully covers them (`GamePageMotion.covers`) and carry on before the page starts to shrink. The screen is composed again for as long as anything on it moves, seen or not.
- A picture that fails to load leaves the last background up. It used to fall back to a blur drawn live on every frame.
- The app once re-sent an unchanged list of running sessions on every poll, which redrew screens that showed it. Only publish when the list actually changes.

### Artwork

- Full screen art is fetched at 3840 wide, pixel for pixel what an Apple TV 4K draws a page at. 2560 was upscaled by half again and looked soft on a 4K TV.
- Cards and posters are fetched small from the server (a card size hero is a ninth of the pixels). Only full screen backdrops are asked for at 4K.
- Decoded images are cached with a cost limit: an eighth of the device's memory, at most room for about a dozen decoded 4K backdrops next to the shelves' art. The cache empties on a memory warning and when a stream goes live. Views hold on to the pictures they show.
- A lazy stack keeps every row it has made, with its state. Cards off screen give up their pictures once those add up to 160 MB, the ones that left longest ago first (`TVRestingPictures`). Never keep a decoded picture in a card's own `@State`.
- At launch only the pictures Home opens on are decoded. The rest are only downloaded to the disk cache (`TVImageCache.warm`). Decoding all of them took hundreds of megabytes and pushed out the ones in use.
- A download stops when the last view waiting for it has gone.
- Only a good answer that decodes stays in the disk cache. A stored error page would otherwise be served as that picture every time.
- Lists with small thumbnails ask for small pictures (`Game.tvThumb`), not the card size.

### Settings

- The Settings light is drawn by the GPU at a third of the screen's size and scaled up. A field this soft looks the same as full size at a ninth of the cost.
- It runs at the screen's full frame rate, but only while Settings is on screen or fading out. It is stopped the rest of the time.
- Its shaders are compiled in the background at launch. Left to first use, SwiftUI compiled them on the main thread as Settings opened, which held the screen for a fraction of a second.

### Watching models

- Do not watch the player from a screen that shows nothing of it. It publishes several times a second during a stream, and everything that watches it is worked out again behind the picture. Take it from the environment instead (`\.player`) to start or end a stream.
- The app root holds its models in `@State`, not `@StateObject`, for the same reason.
- A counter that changes with every packet is not published. The screen that shows it reads it when something else redraws it (`KumoriLink.received`).
- Assigning a `@Published` value announces a change even when the value is the same. Compare first.
- A default value in `@State` is worked out each time the view's struct is made. Put anything slow in a `@StateObject` or load it in `.task`.

### Launch

- Requests that don't need each other's answers run side by side (`AppModel.loadAll`): the library, shelves, membership and running sessions. One after another, each added its own wait to the splash.
- The saved play history is read and added up off the main thread.
- Date readers are made once (`ISODate`). Making one takes far longer than reading a date with it.

### Glass

- Glass and similar effects are prepared at launch, so the first screen that shows them does not stutter.

### The game page

- One frame clock for the motion, stepped to the frame's display time (see 08). Two drivers drew the same frame twice.
- Only values that changed are published, so views watching a spring at rest are not redrawn.

### Kumori Link on tvOS

- `LinkNavigator` walks only the screen on top. Walking the screens underneath made every held press slow.
- A held direction waits for a move still in progress instead of piling up moves, which lagged the app.

### Streaming

- Show the newest frame and drop older ones. Never let a queue of frames build up delay.
- Ask the display link for the stream's rate (see 05).
- Keep heavy work off the decode and network threads. Log only the first few problems of a stream.
- Kumori Link on Android: network lookups once ran on every packet and caused stutter. Run them every few seconds.
- Kumori Link on Android looks at resting sticks again for a moment after their last movement, and then stops. It used to look four times a second for as long as a controller was connected.
- State that a stream shares between threads is marked `@Guarded` (`Launch/Guarded.swift`), which keeps it behind a lock. Use `exchange` where only one caller may win, such as ending a stream.
- `LifetimeTests` opens and closes streams against this machine and checks that they are freed and that their sockets are closed. Add to it when a new part of a stream owns a socket, a timer or a thread.

## Lessons from the other platforms

These come from the desktop and Android apps and apply to any port or fork:

- On Windows, the default timer resolution is about 15 ms. Using it for input polling made the mouse jumpy. Ask for 1 ms timers.
- Read the mouse off the UI thread, and draw a local cursor (as remote desktop clients do) so the pointer never waits on the stream.
- Text rendered into a layer that is later scaled looks pixelated, especially at Windows 125 and 150 percent scaling. Draw text as vectors at its final size.
- On Android, wrapping the hardware decoder in extra layers caused a native crash. Use the decoder directly.
- On Android, release builds' code shrinker (R8) stripped WebRTC classes that are only reached at startup by reflection. Keep rules are needed.
- Pick the codec the box's hardware actually decodes well. On the Amlogic Android box, HEVC was right and AV1 was not.
