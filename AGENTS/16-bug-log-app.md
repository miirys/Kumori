# 16. Bug log: the app around the stream

The second half of the bug log: the interface, the account, library and settings, the local API, and memory and speed. Launching, the picture and input are in 10-bug-log.md, which also shows the shape of an entry. Search both before you fix a bug.

## Interface

### The stats pulled back before they went on when Ctrl+N was pressed again on PC
- Symptom: detailed stats on their way into the corner came back out of it on the next press, and only then left again through the gap.
- Cause: the line and the card shared one way into the corner, so the line could not turn round without the card.
- Fix: the card has a way of its own (`going` and `swallow` in `StreamStats.qml`, `sunk` in `glass.frag`). It goes on out while the line comes back, and turns round only when detailed is asked for again.
- Avoid: `neverBack` in `stats_test` holds the card to what it covers when it is left alone. A press may only bring back what the next state shows.

### The stats jumped when Ctrl+N was pressed quickly on PC
- Symptom: pressed again while the stats were still changing, their numbers went out for a while and came back at once, the line sprang to its full shape halfway out of the corner, or the card flashed over the line.
- Cause: what was drawn asked flags as well as springs. The line's words followed the card's way out as well as their own, the end of the card's way out cut short the line's, a card that still hung on the line was sent through the gap, and how far two pieces run together was swapped for another number as soon as the stats were switched off.
- Fix: what shows in `StreamStats.qml` goes by springs alone, and flags only say where those go. A card that has not let go of the line yet is drawn up into it (`back`). The line and the card each finish their own way out (`dry`, `dried`).
- Avoid: `stats_test` presses at every moment of every change, in all four corners, and compares each frame with the ones next to it. Never put a spring somewhere at once while something it moves can be seen, and never pick between two values by a flag if both can be on screen.

### Fullscreen could leave gaps in the Home shelf on PC
- Symptom: some thumbnails went blank while changing window size.
- Cause: changing the requested decode size dropped the texture still in use by the card.
- Fix: retain the loaded image while its replacement loads.
- Avoid: keep the last usable artwork across changes of display scale.

### A row's highlight stayed over the next page of the in-game menu on PC
- Symptom: a tab pressed quickly after pointing at a row left the row's highlight on the new page for about half a second.
- Cause: a highlight whose row is let go of waits a moment, in case the pointer comes back, and the row had gone with its page.
- Fix: the highlight knows which page its row was on (`page` in `Glide`), and goes with it as fast as its words do.
- Avoid: point at a row, press a tab at once, and look at the first ten frames.

### End Game pressed again at once did nothing on PC
- Symptom: "End this game?" was called off, and End Game pressed again while it faded was not taken.
- Cause: the question was still there and kept every press from what is under it.
- Fix: the button that asked is taken note of, and pressed again it turns the question round (`asker` in `EndDialog`). Nothing else gets through, and Cancel pressed twice is still one answer.
- Avoid: press what opens a panel again 0 to 200 ms after closing it.

### A greyed row turned white as its page left on PC
- Symptom: leaving Stats with the stats off, "Position" was fully white for one or two frames.
- Cause: a page that leaves is disabled as a whole, and a row in a disabled page was drawn as if it were on.
- Fix: a row keeps whether it is grey from before its page was disabled (`grey` in `Entry`).
- Avoid: look at the brightest dot of a grey row in each frame of a page change.

### Two pages of the in-game menu showed through each other on PC
- Symptom: for about four frames of a tab change both pages' words were there, rows were cut by the glass, and turning back halfway made the words jump brighter.
- Cause: a page coming and a page going read their opacity from different curves of one spring, and their side from the tab that was open just then.
- Fix: one curve for both, a spring for where a page lies, and rows that fade with the room the glass has for them.
- Avoid: film a change turned back after 120 ms and look at the frames in between.

### Pressing a switch on PC moved the whole row
- Symptom: the label and switch jumped toward each other.
- Cause: the row scaled around its centre on press.
- Fix: apply press feedback to the switch alone.
- Avoid: check the label position during the press, before release.

### Continuous vibration stopped early on PC
- Symptom: a wireless controller could go quiet with continuous vibration on.
- Cause: the switch only armed the next press. SDL also coalesced identical requests for longer than a motor pulse.
- Fix: the switch starts and stops the test. Alternate the lowest bit of the active motor levels so SDL forwards each renewal.
- Avoid: count actual callbacks on the virtual pad. The last nonzero value can stay in memory after the motors stop.

### Stream settings showed through the Game tab on PC
- Symptom: a clipped Stream page said "Not in your plan" on Ultimate while the lower drawer lagged behind.
- Cause: the old page kept drawing after it lost input. Its children took the disabled state for a plan restriction. The extra line changed the page height during the transition.
- Fix: read eligibility directly so the outgoing page keeps its height during the 2.0 slide.
- Avoid: replay rapid tab changes and check the frames in between.

### A light bar stuck out of the controller trigger on PC
- Symptom: a small pull drew a tall white strip outside the rounded end.
- Cause: the fill was a separate rectangle as tall as the entire key.
- Fix: show travel on a thin track beside the reading. Keep the exit progress space reserved while testing.
- Avoid: check partial travel and holding the exit button as well as rest and full travel.

### Controller tests could keep running after changing tabs on PC
- Symptom: the controller could keep vibrating or stop moving the menus on another tab.
- Cause: a settings page can stay alive while another tab is open.
- Fix: stop testing when the pane or its host leaves the foreground.
- Avoid: check a tab change as well as Back. Destruction alone misses a hidden page.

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

### Back while a game page was opening landed on the tab bar
- Symptom: Select, then Back at once: the page went away, but focus was on the tab bar, so the next Select opened nothing and the next Back left the app.
- Cause: the card gives up focus as the page comes up, and Play had none for the first second or two. With nothing focused the system takes Back itself, pulls the page down without asking it, and picks the tab bar.
- Fix: the page holds focus from its first frame with a clear button (`detail-opening`) that goes away once the buttons are up and Play takes over (`DetailView.holding`). Back then always reaches the page.
- Tried and dropped: catching Back on the screens underneath (it never arrived there), and asking for focus back on the card afterwards (it worked now and then).
- Asking for Play while the clear button was still there did nothing, however often. It has to be removed in the same step.
- Avoid: never show a screen with nothing focused, even for a moment. Test Back at 0, 0.1, 0.25 and 0.5 s after Select (`testBackWhileOpeningEndsOnTheCard`). Record what `UIFocusSystem` says before choosing a fix: three guesses here were wrong.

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
- Fix: take off the width the closing card gives back, then note the place again once the row has settled (`TVExpandingShelf`, since replaced by `TVTileShelf`).

### The four buttons on "The stream stopped" ran out of the panel
- Cause: a fixed size row, wide enough for three. The fourth appears only when the game may still be running and a safer mode is on offer, so no screenshot showed it.
- Fix: four buttons, or large text, stand one under the other. Fixture `app-stream-error-running`.
- Avoid: give every optional button a fixture with all of them on at once.

### A card at the end of a row opened off the screen
- Cause: Down onto a card near the right edge finds the row already in view, so the system does not scroll, and the card then opens to the right past the edge. Seen in the simulator.
- Fix: the row scrolls with the card as it grows, holding its right edge on the safe edge (`TVExpandingShelf`, since replaced by `TVTileShelf`).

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
- Fix: the poster stays unless the wide picture really came. One that failed is asked for again the next time the card opens (`TVExpandingCard`, since replaced by `TVGameTile`).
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

### Values faded on the focused Settings row
- Symptom: under focus, a row's value and details were pale grey on the white platter, 3.7 to 1.
- Cause: `.secondary` on a `Text` is half of the text colour, whatever second level the row sets with `foregroundStyle`. A first fix that only named the levels in `SettingsRowStyle` changed the chevrons and left the text as it was.
- Fix: text in a row uses `.rowSecondary`, which knows whether it is on the platter (`TVRowSecondary`). A unit test holds the colour to 4.5 to 1.
- Avoid: no `.secondary` on text inside a row. After a colour fix, measure the colour in a new screenshot.

### Play came up without focus when a game's page opened slowly
- Symptom: `testBackWhileAPageIsOpening` failed now and then. Its recording shows Play on screen for more than a second with nothing focused.
- Cause: Play is almost clear while the page grows, and tvOS gives no focus to a view that faint. The page asked three times in its first 0.9 seconds, so a slow opening could miss every one.
- Fix: the page asks every 100 ms until focus has stayed on it for three checks in a row.
- Avoid: a fixed number of focus requests on a view that is still fading in. Xcode keeps a recording of a failed test in the results bundle, so watch it before calling a failure slow.

### A game's picture stayed up with no words or buttons
- Symptom: Back and then Select while a game's page was opening left only its art on screen. Nothing answered, and the next Back left the app.
- Cause: until focus reaches the page, tvOS handles Back itself and dismisses the cover. `detail` went nil without `closeDetail`, so the picture, which `MainView` draws, was never taken away, and every later page waited for it.
- Fix: `MainView.pageTakenDown` sends the picture home whenever the page has gone and its picture has not. `testBackWhileAPageIsOpening` checks it.
- Avoid: the system can dismiss a cover without calling its Back handler. Anything drawn for a cover outside it has to be cleared when its item goes nil.

### Closing the screenshot viewer lost your place
- Symptom: after stepping several screenshots along and pressing Back, focus went to the first screenshot opened, not the one just shown.
- Cause: two things. The cards are in a lazy row, which makes them only near the edge of the screen, so the card asked for did not exist. And when a cover closes, the system puts focus back on the control that opened it, after `onDismiss` has run, over the request made there.
- Fix: the row scrolls along with the viewer, and until the right card has kept focus, no other card can take it (`returning` in `DetailView`). A disabled card loses its rounded corners, so they are drawn for that moment. `testScreenshotViewerReturnsToTheOneOnScreen` checks it.
- Avoid: `onDismiss` can only send focus back to the control that opened the cover. To land anywhere else, leave the system no other choice until it has landed.

### Up did nothing from most screenshots
- Symptom: on a game page, Up from a screenshot in the middle or on the right left focus where it was. Only the ones right under Play worked.
- Cause: the buttons' focus section was only as wide as the buttons, on the left. The focus engine looks straight up and found nothing there.
- Fix: the section is as wide as the page. `testScreenshotViewerReturnsToTheOneOnScreen` checks it from the middle of the row.
- Avoid: a short row above a wide one needs a focus section as wide as the page.

### A second quick Back in Settings was lost
- Symptom: (found by reading the code) Back twice in quick succession from a choice page ended on the row that opened it, not on the category.
- Cause: focus is put on that row twice, 60 and 200 ms after the first Back, and the second time took it back from the category.
- Fix: a Back out of the category's own page cancels the landing. `testTwoQuickBacksLeaveAChoicePage` checks it.
- Avoid: a focus request made later must be dropped as soon as the person has moved on.

### Stream Settings could open with nothing focused
- Symptom: (found by reading the code) with a saved resolution the plan does not include, the sheet on a game's page asked for focus on a button that was off.
- Fix: focus goes to the first resolution that can be chosen.
- Avoid: a disabled button never takes focus. Work out where focus can go before asking.

### A game's picture without its page after Play and Details together
- Symptom: (found by reading the code) Details pressed right after Play put up the game's picture behind the stream's screen for two and a half seconds. A game picked while a page had failed to come up was dropped.
- Cause: a page cannot be presented under a screen that is on its way up, and the clean up after a page that never came did not look for a game picked since.
- Fix: `MainView.open` does nothing while the stream's screen is up, and a page that never came is closed the ordinary way.

### Display Chain said it was testing for good
- Symptom: (found by reading the code) after leaving the page during the 120 Hz test and coming back, the row read "Testing 120 Hz…" and the test could not be started again until the page was left once more.
- Cause: the test reports to the page that started it, and that page was gone.
- Fix: a page opened during a test waits for the TV to be handed back.
- Avoid: a closure holding a page's state does nothing for the next copy of that page.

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

### The browser ended on an error page after a store's sign-in on PC
- Symptom: a store connected in Kumori, but the browser said the connection was reset in place of NVIDIA's closing page.
- Cause: `GameStores` takes `StoreSignIn` down as soon as it hears that it worked, and the answer to the browser had not left the socket yet.
- Fix: the answer is flushed before anyone is told.
- Avoid: in a test, delete the object from its own signal, as the app does.

### Playtime on Apple TV carried its lists out over the page
- Symptom: turning a page, or going from By Day to By Game, moved whole groups sideways past the page's edge, and rows were drawn over each other while a day's sessions came out.
- Cause: the list slid with its surfaces on it, the pager under it moved with each page's height, and what unfolded was in its place before the rows below had left it.
- Fix: one list without pages that makes more rows ahead of focus. The lists take each other's place where they stand, and what unfolds takes only the room that is seen of it (`Drawer`).
- Avoid: never move a group's surface sideways, and never fade something in where another row still is.

### What moved under glass shook on PC
- Symptom: under every glass panel and popup, most of all over a game, what moved flickered and seemed to vibrate, while the panel stood still.
- Cause: the small copies the glass reads were drawn at their small size at once, so most of the picture's dots were left out, and other ones in every frame. No copy was late: that was measured.
- Fix: copies are drawn at half the screen's size or more and made smaller by averaging. The glass has the same softness as before (`level` in `glass.frag`).
- Avoid: never draw a page or a stream straight into a texture less than half its size. More blur only turns the flicker into a swim.
