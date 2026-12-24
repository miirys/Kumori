# 10. Bug log

Bugs that cost real time, what caused them, and how they were fixed. Before you fix a bug, search this file: several of these came back more than once. When you fix a new one, add it here in the same shape, in the right section, newest at the bottom of its section.

Entry shape:

```
### Short name of the bug
- Symptom: what the player saw.
- Cause: what was actually wrong.
- Fix: what changed, with the file or type.
- Avoid: the rule that stops it coming back.
```

## Launching and sessions

### Asking for 4K or 120 fps got 1080p60
- Symptom: Settings said 4K or 1440p120, the stream was 1920 by 1080 at 60 fps.
- Cause: the TV client identity over WebRTC is held to 1080p60 by GFN no matter what is asked. The server accepts the request and streams 1080p60 anyway.
- Fix: modes above 1080p60 go through the native NVST route as the PC client (`RequestIdentity`, `NativeRequest`, `Player.tryNative`).
- Avoid: never trust that the mode asked for is the mode streamed. Check the rig's own `monitorSettings` and the decoded size.

### The PC client route over WebRTC never started
- Symptom: launch hung on "connecting" and timed out.
- Cause: asked as the PC client with a WebRTC stream, the rig answers the sign in and then sends only heartbeats, never an offer.
- Fix: that route was removed. The PC client identity is only used with the native stream.
- Avoid: do not reintroduce it without new evidence from a real device.

### Launches died while the rig was still starting
- Symptom: "the server dropped the connection" on games that take a while to start.
- Cause: a version 3 signaling sign in got no offer, and a 12 second re sign in timer fought a separate 30 second watchdog. Each new sign in under the old peer name got `peerRemoved`.
- Fix: version 2 sign in, a new peer name per sign in, one 80 second wait for the offer, at most 3 sign ins and only after a socket closed (`SignalingPolicy`, `SignIn`).
- Avoid: sign in once and wait. Do not add timers that re sign in.

### One failed native launch disabled 4K for a day
- Symptom: 4K stopped working after one bad launch, until the next day.
- Cause: native failures were remembered for 24 hours.
- Fix: a native failure is remembered only within the current launch.
- Avoid: do not cache negative results about routes across launches.

### Resume came back at 60 fps with wrong colours
- Symptom: a 4K or 120 fps session picked up again streamed at 60 fps and looked washed out.
- Cause: every resume asked as the TV client.
- Fix: remember each session's route and mode (`Player.remember`, `Player.recall`), and resume with `adopt` at the session's own mode, as the client that mode needs.
- Avoid: polls, claims and ends must always use the identity the session was created with.

### A picked up session sent no picture forever
- Symptom: resuming a session sat on a black screen.
- Cause: some picked up sessions never send an offer.
- Fix: after 40 seconds without a picture, end the session once and start fresh at 1080p60 as the TV client.
- Avoid: every wait needs a limit and a single, visible recovery step.

### End Game left the game running
- Symptom: after End Game, the session was still listed, or the next launch failed.
- Cause: a session started as one client may refuse an end asked as another, and a single DELETE can fail.
- Fix: `endForSure` sends DELETE to the owning rig and then the region, as the original identity, then as native and TV, and retries until the session is gone. Orphans of this device are swept after backing out.
- Avoid: treat "end" as a loop with a goal, not one request.

### A new launch right after End got a 403
- Symptom: start a game right after ending one, get an error.
- Cause: the old session was still ending on NVIDIA's side.
- Fix: wait up to 30 seconds for an ending session to finish before the new launch.
- Avoid: expect NVIDIA's state to lag a few seconds behind your requests.

### Backing out while a rig was requested showed a "cancelled" error
- Symptom: pressing Back during "Requesting a rig" reopened the stream screen with an error.
- Cause: a cancelled URLSession request throws `URLError(.cancelled)`, not `CancellationError`, so it was treated as a failure.
- Fix: check `Task.isCancelled` and `URLError.cancelled` in the catch.
- Avoid: in Swift concurrency, treat both kinds of cancellation as a cancel.

### Play could restart a running stream
- Symptom: a Play or Resume press from the screen underneath restarted the stream.
- Cause: presses reached the browsing screens while a stream was up or starting.
- Fix: Play and Resume on browsing screens are ignored while a stream is up or starting (logged as "ignored Play/Resume").
- Avoid: when a screen is covered, it must not act on input.

### Play stuck after a stream screen failed to open
- Symptom: Play did nothing until the app was restarted.
- Cause: a launch whose stream screen never came up kept its "starting" state.
- Fix: the state is cleared when the screen does not arrive, and a stream screen asked to go while still being presented is taken down once it arrives.
- Avoid: every state that blocks input needs a way out that does not depend on a callback arriving.

### Games with their own launcher could not be started
- Symptom: some games (often gacha games with a publisher launcher) would not launch or vanished.
- Cause: their store value is NONE or UNKNOWN, and code filtered those out as junk.
- Fix: NONE and UNKNOWN are valid, meaning the publisher's own launcher.
- Avoid: never filter catalog values because they look odd.

### Signed out during NVIDIA outages
- Symptom: the user was signed out for no reason.
- Cause: any error during token renewal, including a 5xx or 429, was treated as a refusal and wiped the keychain.
- Fix: only a definite refusal signs out. A 401 before expiry renews and retries once.
- Avoid: a server error is never a reason to delete credentials.

### Free tier queue waited forever
- Symptom: "In queue" with no progress on a free account.
- Cause: the queue wanted to show an ad, which Kumori cannot play, and the flag was not read.
- Fix: read the ads flag and say plainly that this membership's queue shows ads this app cannot play.
- Avoid: read every flag the official client reads before a session goes live.

### Reconnecting on a dead network hung for 20 seconds
- Symptom: switching the resolution or trying again after the network dropped sat on "Switching to" or "Reconnecting".
- Cause: the wait for the old stream's TEARDOWN raced it against a sleep in a task group, which returns only when every child has finished. The teardown itself waited out the full request timeout.
- Fix: `BoundedWait`, and the teardown gives up after 2 seconds. A new game started later no longer waits at all.
- Avoid: do not use a task group as a timeout around something that ignores cancellation.

### The launch hung for 30 seconds when signaling dropped after the offer
- Cause: the retry only covered a socket that closed before the offer, and the media only carries on by itself once the answer has gone out. In between, nothing happened until the picture's deadline.
- Fix: `StreamEngine` ends the attempt at once if the socket closes before the answer was sent.

### Every launch after End Game waited 30 seconds
- Symptom: (found by reading the code) end a game, start another, and "Finishing your last session" stayed for half a minute, every time until the app was closed.
- Cause: an ended session was only taken off `AppModel.ending` when ending it failed. After a normal end it stayed there.
- Fix: `Player.endForSure` always finishes with `doneEnding` or `windingDown`. A session the server still lists stays off Home through a separate set.
- Avoid: a set that holds something back needs a way out on every path, success included.

### Cancel brought the waiting screen back
- Symptom: Cancel in the queue closed the screen, then it came back and stayed on "Preparing your rig".
- Cause: cancelling a task makes its request in flight fail like any other. The queue loop counted that as a missed poll and went on to set the session and the phase of a launch that was over.
- Fix: every step of a launch checks for cancellation after a wait and before it changes the player (`Player.waitForSeat`, `giveBackIfCalledOff`, `ModeLadder.run`).
- Avoid: a `catch` inside a cancellable loop has to look at `Task.isCancelled` before it carries on.

### Play did nothing for some seconds after leaving a game
- Symptom: Play or Resume right after leaving a 4K or 120 fps game showed nothing for up to five seconds.
- Cause: the launch waits for the last native stream's teardown, and the player had no phase until that was over.
- Fix: `Player.begin` sets the first waiting text before it waits for anything.
- Avoid: a press has to change the screen at once, whatever the work behind it waits for.

### A dropped connection came back in 1080p
- Symptom: the network dropped during a 4K game, and Try Again reconnected at 1080p60.
- Cause: any failure before a picture counted against the native route, a request that never left the Apple TV included.
- Fix: only an answer from the session service starts the fallback. A route that has shown a picture in this launch is kept, and a mode change that fails goes back to the mode that played (`Player.lastLive`).
- Avoid: ask what a failure says about the route before leaving the route.

### Try Again asked for a session that was over
- Symptom: "That session has ended", and the same after every Try Again.
- Cause: the ended session was kept as the one to go back to.
- Fix: `SessionError.gone` clears it, so Try Again starts the game fresh.
- Avoid: when the service says a session is gone, forget it everywhere.

## Picture and display

### Black screen while video was decoding
- Symptom: a 4K stream went live, the stats showed decoded frames, the screen stayed black.
- Cause: WebRTC's Metal view silently skipped frames in formats it cannot draw.
- Fix: draw with `AVSampleBufferDisplayLayer` in `PictureView`.
- Avoid: when frames decode but do not show, look at the display path first.

### 120 fps stream shown at 60 to 100
- Symptom: stats said 120 decoded, the screen showed fewer.
- Cause: the display link ran at the system's default rate, slower than the HDMI mode.
- Fix: ask the display link for the stream's rate. Show the newest frame and skip one after a second of standing backlog.
- Avoid: always set a display link's preferred rate explicitly.

### 4K60 held at about 29 Mbps and 48 fps with micro stutters
- Symptom: soft picture and stutter on native 4K.
- Cause: the VQOS ceiling equalled the starting bitrate, and `linkCapabilityKbps` carried measured throughput.
- Fix: a ceiling of at least 100 Mbps and twice the target, and the official client's flat link figure.
- Avoid: copy the official client's QoS numbers exactly; they feed NVIDIA's rate control.

### Lost frames on longer network paths
- Symptom: frequent keyframes and freezes on connections with more than about 70 ms round trip.
- Cause: a gap was given up 80 ms after it was seen, before a resend could arrive.
- Fix: NACK waits grace plus round trip plus margin, capped at 200 ms.
- Avoid: timeouts on network recovery must scale with the round trip.

### Garbage on screen after a decode error
- Symptom: smeared or broken picture until the next keyframe.
- Cause: after VideoToolbox rejected a frame, a fresh decoder session got delta frames with no reference.
- Fix: re-arm the first keyframe gate with every teardown and ask for a keyframe.
- Avoid: a new decoder session must always start on a keyframe.

### Crash the moment a stream screen opened (tvOS 27)
- Symptom: the app aborted when a stream started.
- Cause: tvOS 27 removed `UIWindow.avDisplayManager`, and the app asked for it unconditionally.
- Fix: check that it exists before use.
- Avoid: guard every API that a new tvOS might remove, especially display and private APIs.

### The interface stuck at 50 Hz after a stream
- Symptom: Home felt laggy after playing.
- Cause: when the saved mode was not listed, the code fell back to the display's "preferred" mode, which can be 4K at 50 Hz.
- Fix: restore only the exact saved mode, and keep the interface at 60 (`keepInterfaceAtSixty`).
- Avoid: never pick a display mode the user did not choose.

### HDR lost after every 120 fps stream
- Symptom: after a stream, the interface was in SDR.
- Cause: the mode to restore was read at stream start, after the system had already left HDR.
- Fix: read the interface's mode at launch and on returning to the foreground, before any stream.
- Avoid: save state before anything has a chance to change it.

### Frozen frame with nothing focused after a 120 Hz stream
- Symptom: after ending a 120 fps game, the screen froze and no button had focus.
- Cause: switching the HDMI mode back while the stream screen was being dismissed stalled the dismissal.
- Fix: switch back only after the stream screen has gone, then refocus.
- Avoid: never change display modes during a transition.

### One socket leaked for every native stream
- Cause: the video receiver's read source closed the socket in its cancel handler through a weak reference, and the receiver was usually gone by then. The sockets reserved for a second RTSP endpoint were dropped without closing as well.
- Fix: the handler closes the descriptor itself when the receiver is gone, and a reservation closes its socket when it is released.
- Avoid: a dispatch source's cancel handler must own what it closes.

### A leftover OpenSSL error could end a healthy stream
- Symptom: found by reading the code. Not seen on a TV.
- Cause: OpenSSL keeps its errors in a queue per thread. `SSL_get_error` reads that queue, so an error left by anything else on the thread looked like the stream's own failure.
- Fix: `NvstDtlsHandshake` clears the queue before each call to `SSL_read`, `SSL_write` and `SSL_do_handshake`.
- Avoid: never call `SSL_get_error` without clearing the queue before the call it asks about.

### The first frames of a new stream belonged to the old one
- Cause: a decoder hands over a frame or two after its stream was closed. One of those restarted the frame pacer with nobody left to stop it, or counted as the next stream's first picture.
- Fix: `PictureFeed` gives each stream a number and drops frames from any other.

### A mute was lost after a reconnect
- Cause: the native audio device is made only after the DTLS handshake, and a mute set before that went nowhere.
- Fix: `NvstNativeBundle` keeps the mute and applies it when the device is made.

### Loss after a keyframe left the picture broken
- Cause: keyframe requests are limited to one each 0.25 seconds, and the rest were dropped, even for a loss that came after the keyframe the first one brought.
- Fix: a request for a newer loss is put off to the end of that time instead (`NativeStreamKeyframeThrottle`).

### Audio clipped
- Symptom: loud, distorted game audio.
- Cause: WebRTC's audio source volume was set to 10 (a gain), about 20 dB too loud.
- Fix: 1.0.
- Avoid: check what a "volume" property's scale is before setting it.

### A native stream went live before it had a picture
- Symptom: a black screen that counted as playing, with no fallback.
- Cause: a received frame was reported as a decoded one until the decoder had a count of its own.
- Fix: `NativeEngine` reports the decoder's own count.
- Avoid: only a decoded or shown frame means there is a picture.

### The keyboard took the stream apart
- Symptom: coming back from tvOS's keyboard, the game could be black or at another refresh rate.
- Cause: a full screen keyboard makes the stream screen disappear, and that ran the same cleanup as leaving the stream.
- Fix: `StreamController` cleans up only when it was sent away, and `StreamPresenter.hide` does it when the screen goes while covered.
- Avoid: `viewDidDisappear` also means covered. Check which one it is.

## Input

### A connected controller did nothing in the game
- Symptom: the Controllers page showed every press, the game ignored them.
- Cause: the pad was never registered, the connected bitmap lacked the XInput bits, and the session did not ask for a gamepad.
- Fix: see 06, "Getting a gamepad to work in the game at all".
- Avoid: compare bytes with a known good client (`tvos/InputTests` checks against the desktop encoder).

### A pad that reconnected mid game was ignored
- Symptom: after a controller slept and woke, the game stopped responding to it.
- Cause: report sequence numbers restarted at 1, so the rig dropped them as older than its last one.
- Fix: sequence numbers keep counting across reconnects, on both routes.
- Avoid: never reset a counter the server compares against.

### Native input never opened
- Symptom: found by reading the code. A native stream could play while the controller did nothing in the game.
- Cause: input needs both the rig's input version and an open control channel, and was only tried when the version arrived. Arriving first, it was never tried again.
- Fix: it is tried again when the control channel opens.
- Avoid: when something waits for two events, try it on both.

### Playing with the sticks alone counted as idle
- Symptom: the idle timer could end a session someone was playing.
- Cause: each report was compared with the one before it, and a stick pushed slowly moves less than the margin between two reports.
- Fix: `ActivityGate` compares with where the controller last counted as used.

### Holding Menu also paused the game
- Symptom: opening Kumori's menu opened the game's pause menu too.
- Cause: Start was sent as soon as Menu went down.
- Fix: a tap is Start, a 0.6 s hold is Kumori's menu (`PadLogic`).
- Avoid: decide what a press means before sending anything.

### Resume or Back landed in the game as a press
- Symptom: closing the menu with A or B also pressed A or B in the game.
- Fix: buttons held when the game gets control back are suppressed until released.

### Players reshuffled when one controller left
- Fix: fixed slots that a pad keeps while connected, with a neutral report for the one that left.

### The camera drifted on its own
- Symptom: the game camera crept with no one touching the stick.
- Cause: a resting stick is never exactly centred.
- Fix: a 10 percent radial dead zone on both sticks in the game path, 8 percent at the Link box.

### Full diagonals reached only 70 percent
- Cause: the stick vector was capped to the unit circle.
- Fix: clamp each axis instead.

### A ended up on the wrong card with Kumori Link
- Symptom: pressing A with a Link controller opened the neighbouring game.
- Cause: selection used whichever accessibility element overlapped the focused card while the row was still resizing.
- Fix: A runs the focused card's own action.

### Held directions kept repeating, or flicked back the other way
- Cause: a stick springing back past centre read as a flick; a lost release never ended the repeat; a release went only to a pad that had left.
- Fix: rebounds after a release are ignored, a silence longer than the box's resend interval ends the repeat, and dropping the lead pad resets the navigator.

### A pad stuck or deaf after a Link box restart
- Cause: the box sends a pad's "left" packet only once, and per slot sequence checks outlived a box restart, so every new packet looked old.
- Fix: the newest packet's slot mask drops pads it no longer lists, a slot quiet for 1.2 s is let go and dropped at 3.5 s, a sequence far behind means a restart, and BYE clears sequences (`LinkFreshness` in `PadLogic.swift`, with tests).

### Kumori Link packet crash
- Symptom: the app crashed on a malformed packet.
- Cause: a packet shorter than 4 bytes was read past its end.
- Fix: length check before reading.
- Avoid: check lengths before reading any network data.

### Link B closed the app
- Cause: `.onExitCommand` on the root screen let B fall through to the system.
- Fix: `.onBack(perform:)` from `LinkBack.swift`, and the root screen keeps B.

### A swallowed after a stream ended
- Cause: controllers were not handed back to the interface when the stream screen went.
- Fix: hand them back when the screen closes.

### Kumori Link never found the box again
- Symptom: after the box restarted, or its app was closed and opened, Settings kept saying the box wasn't found until Kumori was restarted.
- Cause: a receive error ended the receive loop and nothing started it again, and a connection kept the address the box had at first.
- Fix: a connection that failed or heard nothing for 8 seconds is replaced (`KumoriLink.tick`). Not yet seen on a device.
- Avoid: never assume a UDP connection heals by itself.

### Two Apple TVs swapped the Link box every second
- Cause: every HELLO from another session took the box, and both sent one a second.
- Fix: a session that was replaced can't take it back until the new one is done (`Relay.hello`, with a test).

### Link's B did nothing on a tab shown for the second time
- Cause: the action was registered only when the screen's frame changed, and it was the one from the first draw.
- Fix: it is registered on appearing, and every update brings the newest action (`LinkBack.swift`).

### Kumori Link crashed at start on Android 7
- Cause: `Resources.getFont` and `ValueAnimator.areAnimatorsEnabled` need Android 8.
- Fix: fonts come from assets and the animation setting is read directly. Not run on an Android 7 device.
- Avoid: run `:link:lintDebug`. CI does now.

### Link stopped relaying after being opened twice
- Cause: the old screen was destroyed after the new one started, and stopped the relay they share.
- Fix: the relay has an owner, and only the owner stops it (`Link` in `LinkActivity.kt`, with a test).

### A Link controller stuck after leaving the app
- Symptom: a button or stick held while opening another app stayed held on return.
- Cause: Android sends no release to a window that lost focus.
- Fix: every controller is let go when focus is lost.

### Wrong title or missing hint in Kumori Link
- Symptom: with a controller connected the hint never appeared, or the title stayed on the state before.
- Cause: a label changed again during its fade compared against the text on screen instead of the one it was fading to.
- Fix: `Label.say` keeps the text it wants (`LinkScreen.kt`, with a test).

### Rumble kept running, or stopped too early, on a Link controller
- Cause: packets were put at the front of the queue, so two that arrived together were handled in reverse.
- Fix: packets are handled in order, and motors stop when the Apple TV leaves. Tested without a device only.

### A Kumori Link controller could not press Cancel
- Symptom: while a 4K or 120 fps stream was connecting, a relayed controller did nothing on the waiting screen.
- Cause: the game was given input from the moment the rig played, up to 30 seconds before a picture.
- Fix: the game owns input from the first picture on.
- Avoid: whoever is on screen owns input. Local and relayed controllers follow the same rule.

### The first press after a stream was lost
- Symptom: after a stream ended, or after another controller opened the menu, the first press on a relayed controller did nothing.
- Cause: the whole first report counted as already held, the new press included.
- Fix: `KumoriLink.navigate` adopts what was held before that report, then handles the report.
- Avoid: adopt the old state, never the new one.

### Link's B went back on the screen underneath
- Symptom: on a game's page opened from Playtime, B on a Kumori Link controller moved Settings behind it and left the page open.
- Cause: `LinkBack` took the smallest screen around the focused item, and the Settings pane is smaller than the page over it.
- Fix: the newest screen whose frame holds the focus wins (`LinkBack.action(around:)`, checked by `LinkBackTests`).
- Avoid: a covered screen stays registered. What is on top is what appeared last, not what is smallest.

## Interface

### Home jumped and the game page ended up shrunken with black borders
- Symptom: opening or closing a game page made the screen jump; the page sometimes stopped at about two thirds size with rounded corners and black borders.
- Cause: Home was scaled behind the page, and the motion had two frame drivers and no backstop.
- Fix: Home only dims. One display link clock with a SwiftUI backstop (see 08).
- Avoid: never scale the screen behind a page. This came back twice.

### A dropped frame threw the game page's words off the screen
- Symptom: scrolling a game page, its words sometimes jumped far away and back for a frame.
- Cause: the scroll links are very stiff (0.018 s). Stepped twelve times a frame they are only stable up to a frame of about 29 ms, and one dropped frame at 60 Hz is 33 ms. In a test, one dropped frame put the words more than 500 pt out.
- Fix: `MotionSpring.step` solves the spring exactly for any frame length (`GamePageMotionTests`).
- Avoid: never step a stiff spring by adding up small steps. Test springs with a 1/30 s frame.

### The game page's picture trailed behind the page as it opened
- Symptom: a black band beside and under the picture while the page grew.
- Cause: the picture faded in inside `withAnimation`, which animated its size along with its opacity while the page's springs were resizing it every frame.
- Fix: art fades with an animation scoped to its opacity (`ArtArrival`), and nothing the springs place takes an animation from outside.
- Avoid: see "Things learned the hard way" in 08.

### Lower sections stayed dim after a quick up and down
- Symptom: on a game page, a screenshot or a column stayed grey and dim under focus.
- Cause: moves waiting in the reveal's queue were kept when focus turned around, and an old "tuck away" fired after the new "reveal".
- Fix: `setFocusSection` drops what is still waiting for a section before queueing its new move.
- Avoid: anything delayed must be cancelled by whatever reverses it.

### The background blinked darker while moving quickly along a shelf
- Symptom: moving steadily across games, the blurred background dimmed for a moment.
- Cause: with more than three pictures fading in, the oldest was taken away, and it was the only one fully drawn.
- Fix: the next picture waits until there is room (`TVAmbientBackdrop`).
- Avoid: never remove a layer before what covers it is opaque.

### Ghost title through fades
- Cause: a fallback text title sat under loaded art.
- Fix: placeholders hide their name and panel once the picture is in memory.

### Banner Details snapped back
- Symptom: going back from the banner's Details, the picture sat on top for about 2 seconds, then the banner snapped on.
- Fix: see 08, "The Home banner's Details".

### Blank game page with no way back
- Cause: a page opened while the previous one was still being dismissed.
- Fix: do not open a page while the last is dismissing, and take the picture away if the page never comes up.

### End Game confirmation reported both End and Cancel
- Cause: a 0.35 s fallback that ends the session when the dialog's dismissal is not reported cleared the confirmation, so the late dismissal also called cancel. Caught by the focus tests.
- Fix: mark the presentation handled when the fallback ends it.

### Text 160 pt from the edge
- Cause: `TVTokens.safeX` added inside a full screen view that already has the system safe area.
- Fix: no extra inset outside `TVPage`.

### Settings sidebar pushed Sign Out off the screen
- Cause: a new row was added without checking the column's height.
- Avoid: check every list at the largest text size.

### Search said "Nothing found" while loading
- Cause: results started empty and errors were turned into an empty list.
- Fix: loading, empty and error are separate states (`TVStatusView`).

### The same time left read differently on two screens
- Symptom: Settings said "12 h" left where the in-game menu and the game page said "12 h 40 min", and a month with nothing played said "1 min".
- Cause: three separate functions turned seconds into words, and one rounded everything up to a minute.
- Fix: `TimeLeft.label` writes every time left, and `PlaytimeFormat.duration` says "None" for zero.
- Avoid: do not write another duration formatter.

### The stats said "2,560 × 1,440"
- Cause: `Text("\(width)")` is a localized string, and SwiftUI groups the digits of a number inside one.
- Fix: `Text(verbatim:)`, or build a `String` first.
- Avoid: never put a bare number that can pass 999 inside a `Text` literal.

### Genres read "Rpg" and "Free To Play"
- Cause: the catalogue's upper case names went through `capitalized`, which knows no initials.
- Fix: `Game.genreLabel` in `Net/Models.swift`, run once when the catalogue is read.

### A refused request was blamed on the sign in
- Symptom: an HTTP 403 said "Your sign-in has expired".
- Cause: 401 and 403 shared one message, though the sign in has already been renewed by the time a 403 reaches the screen.
- Fix: 403 says GeForce NOW refused the request and keeps the number (`HTTP.json`, `Cloudmatch.message`).

### Screen saver blocked on the "stream stopped" screen
- Cause: the idle timer was released only when the stream screen disappeared.
- Fix: release it when the stream ends.

### Reaching the last Playtime page threw focus out of the page
- Cause: the next and previous buttons were disabled at the ends, so the press that reached the last page disabled the button under focus.
- Fix: the arrow dims and a press past the end is ignored.
- Avoid: never disable a control that can hold focus. Dim it and ignore the press.

### Down from a card landed a card or two to the right
- Cause: a row noted where the focused card was in the moment focus arrived, while the card on its left was still open and had not closed yet.
- Fix: take off the width the closing card gives back, then note the place again once the row has settled (`TVExpandingShelf`).

### The four buttons on "The stream stopped" ran out of the panel
- Cause: a fixed size row, wide enough for three. The fourth appears only when the game may still be running and a safer mode is on offer, so no screenshot showed it.
- Fix: four buttons, or large text, stand one under the other. Fixture `app-stream-error-running`.
- Avoid: give every optional button a fixture with all of them on at once.

### A card at the end of a row opened off the screen
- Cause: Down onto a card near the right edge finds the row already in view, so the system does not scroll, and the card then opens to the right past the edge. Seen in the simulator.
- Fix: the row scrolls with the card as it grows, holding its right edge on the safe edge (`TVExpandingShelf`).

### Select on Account, Playtime, About or Controllers relied on the system to pick a row
- Symptom: in the simulator, focus asked for that way stayed on the tab bar.
- Cause: `resetFocus` was used for pages with no row that opens something.
- Fix: every page names the row that takes focus (`SettingsFocus.item`).
- Avoid: move focus with `FocusState`, to a named row.

### Text at the end of a page could not be scrolled to
- Cause: the Legal text on the About page sat under the last row and could not take focus. A tvOS page scrolls only as far as focus goes.
- Fix: it is a row like the others.
- Avoid: nothing goes under the last focusable row of a page.

### A focused card turned black when its wide picture was missing
- Symptom: a card opened under focus and its poster faded out over nothing.
- Cause: the wide picture counted as ready once its download had ended, also when it had failed or there was no address for it.
- Fix: the poster stays unless the wide picture really came. One that failed is asked for again the next time the card opens (`TVExpandingCard`).
- Avoid: "finished" is not "arrived". Check what a load returned.

### Back from a choice page jumped into it again
- Symptom: Back right after opening Resolution or another choice page sometimes put focus back on the page that was leaving.
- Cause: the page asks for focus up to four times while it slides in, and kept asking on its way out.
- Fix: it stops once Settings shows another page (`SettingsNav.page`).
- Avoid: a view that is animating out still runs its tasks. Check that it is still the one on show.

### Playtime moved with Reduce Motion on
- Symptom: details slid out from under a session, and the page number rolled.
- Cause: the page used its own springs and `.move` transitions without reading `tvReduceMotion`.
- Fix: one animation for the page and one transition, both of which follow the setting (`PlaytimePage.motion`, `unfold`).
- Avoid: a new `withAnimation`, `.transition` or `.contentTransition` needs its Reduce Motion version in the same change.

## Account, library and settings

### Signed out after a restart although the sign in was still good
- Symptom: (found by reading the code) the sign in ended about a day after it was made, or was gone after the app was closed at a bad moment.
- Cause: two things. The user id needed for a renewal was read from the ID token, and a renewed answer does not always have one. The keychain entry was deleted before the new one was added, so an interruption between the two lost it.
- Fix: `Tokens.user` keeps the id, and `Keychain.save` updates the entry in place.
- Avoid: save what the next renewal needs, not only what this answer happened to contain.

### A failed lookup looked like an empty library
- Symptom: (found by reading the code) "No games" on an account full of games.
- Cause: GraphQL answered 200 with an error and no `apps`, which was read as an empty list.
- Fix: `Nvidia.apps` throws when the list itself is missing.
- Avoid: tell "nothing there" from "no answer" where the answer is parsed.

### Another account saw the last one's play history
- Symptom: (found by reading the code) after signing out and in as someone else, Playtime still counted the first account's games.
- Cause: the play history and the stream history are stored on the device, not per account.
- Fix: `AppModel.claimHistory` clears both when a different account signs in. The same account signing in again keeps them.
- Avoid: anything stored about an account needs to know whose it is.

### Settings said 50 Mbps while 38 was used
- Symptom: the bitrate row showed 50 Mbps on a new install, and 1440p at 120 fps asked for 38.
- Cause: "nothing picked" was shown as the default number, while each mode used its own balanced rate.
- Fix: the list starts with Automatic (`Settings.bitrateChoice`, 0).
- Avoid: when the app decides for the player, the row says Automatic.

### 4K at 120 fps was offered and streamed at 60
- Symptom: Settings accepted 4K with 120 fps, and every launch came up at 60.
- Cause: the Apple TV puts out 4K at 60 Hz at most, so the launch lowered it without a word.
- Fix: `Capabilities.check` blocks more than 60 fps at 4K and says "Up to 1440p". A saved 4K at 120 loads as 4K at 60.
- Avoid: do not offer a setting that no launch can honour.

### No server location was ticked
- Symptom: the row said Automatic, but its page showed no choice as the one in use.
- Cause: the saved location was no longer offered, and only the row allowed for that.
- Fix: the list treats a location that is gone as Automatic too.
- Avoid: a row and the page it opens must read the setting the same way.

## Local API and diagnostics

### The local API held connections and stalled the interface
- Cause: a connection that never finished its request was held forever; an old listener's late cancel marked the new one stopped; `/log` walked every log line on the main actor.
- Fix: idle connections are dropped, a replaced listener's late states are ignored, HEAD gets no body, the log is filtered in the store and read off the main thread.

### An ended stream reported as live
- Cause: `/stats` said live while the ended screen was up, and input counters read zero because they had moved.
- Fix: report the last stream as ended, with its last counters.

### Play history lines never reached the device log
- Cause: they were logged below notice level.
- Fix: every history request is kept and served at `/playtime`.

### The local API stopped answering after the TV slept
- Symptom: (found by reading the code) Settings showed the API running, and nothing answered on its address.
- Cause: tvOS took the port from the suspended app without telling the listener.
- Fix: `LocalAPI` closes when the app goes to the background and opens when it returns.
- Avoid: open sockets again on return instead of trusting their last state.

### Send Log froze the page
- Symptom: after pressing Send Log, nothing moved until the report was saved.
- Cause: the system log was read and the file written on the main thread.
- Fix: both happen off it (`LogReport.save`).

## Memory and speed

### Launch decoded hundreds of pictures nobody saw
- Symptom: high memory use after launch, and pictures that had to load again when scrolled to.
- Cause: the launch prefetch decoded about 280 posters and wide pictures into a cache with room for 160, so most were thrown away again before use.
- Fix: decode only what Home opens on, and only download the rest (`TVImageCache.prefetch`, `TVImageCache.warm`).
- Avoid: a prefetch must fit in the cache it fills.

### Pictures blanked and faded in again when a screen came back
- Symptom: tiles went empty for a moment after a stream or a tab change.
- Cause: a view's `.task` runs again each time it comes back on screen, and it cleared the picture it was showing when the cache no longer held it.
- Fix: the view remembers which address its picture came from and keeps it (`TVPicture`).
- Avoid: work in `.task` must allow for the view already being set up.

### Scrolling through a big library kept every picture in memory
- Symptom: memory grew with every row scrolled past and never came back.
- Cause: lazy rows are kept once made, and each card held its decoded picture itself, outside the cache and its limit.
- Fix: pictures off screen are let go of, oldest first, past a limit (`TVRestingPictures`).
- Avoid: a cache limit only counts what nothing else holds on to.

### A stream redrew the screens behind it
- Symptom: none visible, but main thread work several times a second during a stream.
- Cause: the app root, Home and the game page watched the player only to call it, and every stat it published worked them out again.
- Fix: `StreamWatcher` watches it alone. The others take it unwatched from the environment.
- Avoid: see "Watching models" in 09.

### A failed reload emptied the screen
- Symptom: shelves and the membership disappeared after a reload with a bad connection.
- Cause: a request that failed was stored as an empty answer.
- Fix: what could not be fetched stays as it was (`AppModel.loadAll`).

### Backing out of a launch left the native receiver running
- Symptom: (found by reading the code) none on screen. A socket and a thread stayed busy, sending to the rig's address many times a second, until Kumori was closed.
- Cause: `NvstNativeBundle.prepare` runs on another thread than `close()`. A close that landed in the middle found no transport to stop, marked the bundle closed, and `prepare` then started one that nothing would ever stop.
- Fix: the transport is handed over under the same lock that `close()` takes. If the bundle is already closed, `prepare` closes the transport and throws. `Signaling.connect` had the same gap and runs on its own queue now.
- Avoid: when making something takes time, check that it is still wanted at the moment it is stored, under the lock that the close uses. `LifetimeTests` closes streams at different moments and checks that they are freed.

### The display test ran on after its page was left
- Symptom: (found by reading the code) after leaving Debug during the 120 Hz test, the app was woken for every refresh from then on.
- Cause: the run loop keeps a `CADisplayLink`, and the link only knew the probe weakly. With the probe gone nobody was left to stop it.
- Fix: the link's target stops the link when the probe is gone (`DisplayProbe`).
- Avoid: a weak target needs its own way to stop the thing that calls it.

### Every video packet searched its whole block
- Symptom: (measured in a test program) with error correction in use, each packet cost about 2.4 microseconds at 80 packets a frame, and more the larger the frame.
- Cause: `NvstFecRecovery` looked up every packet of the block each time one arrived, to see if any was missing. The stats also kept lists that grew by three numbers a second, and were copied again each time something read them.
- Fix: packets are counted as they arrive, which brought it to about 0.9 microseconds, and the lists are gone.
- Avoid: nothing on the receive path may take longer the larger the frame or the longer the stream.
