# 07. UI rules: the look, what was approved, what was rejected

Kumori's look was reached through many rounds of feedback on a real TV. The rules below are the result. Each comes with the reason, so you can apply it to screens that do not exist yet. Motion has its own file (08).

`tvos/DESIGN-SYSTEM.md` is the original design guide and is still right about the components, tokens and fixture harness. Some of its rules were later changed by approved designs. Where it disagrees with this file, this file wins. The changes are listed at the end.

## The overall look

- Black, not dark grey. The canvas is near black (`TVColor.canvas`, #080808), with a soft rosy charcoal light wandering over it. The app is meant for OLED TVs, where black is off. A "dark" background that is visibly grey was rejected.
- Monochrome chrome. Text and controls are white and shades of grey. Colour comes only from game art. No accent colours in the interface, no coloured ink, no pink or green highlights. A hot pink banner from an early version was called out as not belonging.
- Art is the hero. Let game artwork, type and the system's own focus do the work. Decoration competes with the art.
- Restraint like Apple's own apps. When unsure, look at how the Apple TV app, Music or Settings handles the same thing, and do that. Generic "AI made" interfaces were rejected outright: random translucency, pills with glowing dots, cards inside cards, and decorative effects that mean nothing.

## Things that were rejected, and must not come back

- Pills, chips and badges with dots. A "Running" pill with a pulsing dot was rejected twice. Running state is said in words: the button reads "Resume" and a quiet caption says "Still running".
- Glows and halos. Glowing circles, glowing dots, soft coloured glows behind panels.
- Outlines and rings. No 1 px borders, no focus rings, no outline to show the selected choice. A selected choice is a brighter fill. Focus is a lift with two short lights in the edge at opposite corners (`TVGleam`), the system's own lift, or a filled white platter. The lights are not an outline: they fade out along the edge and never close into a ring, and nothing spreads outside the shape.
- Thin fonts and hairlines. No light or thin weights, no hairline dividers, no near identical dark shades side by side.
- Fallback title text under artwork. When a game's art has loaded, no text title may sit behind it. It showed through every fade and cross fade as a faint ghost title. Only show a text title when there is no art at all.
- Repeated helper tags. A resolution picker that said "Shown at 60 Hz" on every row looked like spam. Say a thing once, in one place, or not at all. The current picker is separate Resolution and Frame rate steppers, with no "Shown at 1080p 120 Hz" line.
- Hand made glass. A custom blur and tint for buttons looked like blurred plastic and had jagged, aliased edges, "like a game at 720p with no anti aliasing". Use the system's glass.
- Whole page zoom transitions, Ken Burns drifts on the interface, breathing effects.
- Centred layouts where the content belongs on a left edge.
- Mono ALL CAPS labels as decoration.
- Showing "OpenNOW" anywhere in the user interface. Credit belongs in the licence notices, not in the product.

## Words

The wording rules matter as much as the visuals. Copy that sounds machine written was rejected repeatedly.

- Short, plain, human. Write what a thoughtful person at Apple would put on the screen.
- No "fun fact" notes. Settings rows do not explain what the setting technically does ("renders to screen in low latency mode"). If a choice needs a sentence to be understood, the choice is badly named.
- No filler, no marketing tone, no exclamation marks, no emoji.
- No em dashes and no middle dots as separators in readouts. Use a comma, a line break, or separate labels.
- Fewer full stops in notices. A notice reads as one natural sentence, not several short choppy ones.
- A notice over the stream is one sentence with no full stop at the end. If it needs two thoughts, join them with "so" or "because".
- Raw protocol errors never reach the screen. Give `Player.end` a plain sentence as `message` and the exact cause as `detail`, which goes to the 4K log on the Debug page and to the stream history. GeForce NOW's own error numbers do stay on screen, because support and forums go by them.
- One word for one thing: "playtime" (not "play time"), "rig" for the cloud machine (GeForce NOW's own word), "Bitrate", "Latency", and "Resend Requests" wherever those numbers show.
- Times: "42 h", "2 h 40 min", "35 min", "Under a minute", "None". `TimeLeft.label` and `PlaytimeFormat` are the only places that write them. Settings and the in-game menu once said different things for the same time left.
- Counts always handle one ("1 game", "2 games") and use `formatted()` once they can pass a thousand.
- A value that is missing reads "Unavailable" in Settings and "--" in the stats, never a dash character.
- Labels are not in capitals. The one exception is the publisher above a game's title, which is part of the approved page.
- Apostrophes on screen are typographic, written `\u{2019}`.
- Icon-only buttons need an `accessibilityLabel` in words.
- Error messages name the problem and the way forward ("Your plan doesn't include 4K. Streaming at 1440p.").
- Store names: the store button shows the full name. Short names only in the small hours caption (see 04).
- Never say anything about the specific person's own TV or setup in the interface. The app is for everyone.

## Glass

- Use the system glass (`.glass` button style, Liquid Glass on tvOS 26 and later). The Home banner's Play button is the reference: every other glass button must match its edges and material.
- Glass is for controls and things that float: buttons, the in stream menu, pop ups, dialogs. Not behind every label, and not as panels inside panels.
- Reduce Transparency and tvOS before 26 get an opaque neutral panel instead.
- Prewarm glass effects at launch, so the first screen that shows them does not stutter (see 09).

## Layout

- Safe area: text and buttons sit on the 80 pt horizontal safe edge (`TVTokens.safeX`), 60 pt vertical (`safeY`). Artwork and video may bleed to the screen edge.
- A full screen view that is not inside `TVPage` (the game page, the stream screens) already gets the system's 80 pt safe area. Adding `TVTokens.safeX` again puts its text at 160 pt. This mistake was made and shipped once.
- Other tokens: gutter 40 pt, art corner radius 16 pt, panel radius 24 pt, row height 76 pt.
- Never put `accessibilityIdentifier` on a container. It replaces the identifiers of the views inside it, which breaks UI tests and Link selection.
- Every focusable game is keyed by its game id (`lockup-<id>`). Art arriving late must never change a frame's size. Back from a game page restores focus to the tile that opened it (`BrowseMemory`).
- Check that nothing outgrows the screen. Adding a Playtime row to the Settings sidebar once pushed Sign Out off the bottom. A sidebar with too much empty space at the bottom was also called out. Test with larger text (`-typeSize ax3`).
- Glass over a running game (a notice, the idle warning) is as wide as its words. Put a width limit outside the glass, not inside, or a short notice becomes a long empty bar.
- Text over art always has a scrim behind it. Text colours pass 4.5 to 1 contrast (unit tested).

## The screens as approved

### Home

- A full width banner at the top with Play (system glass) and Details. It turns between the game to go on with and the last few played: Left on Play and Right on the last button turn it by hand, and by itself it turns every 9 seconds, at most twice round, never with a game running, Reduce Motion, the page scrolled, or anything over Home. Its picture is the reference crop for the Details transition (see 08).
- Shelves of wide tiles (`TVGameTile`), as on the PC: the game's art with its own logo from NVIDIA, or its title where there is no logo. Four across at default text size, fewer at larger sizes. Under focus a tile lifts, the lights travel round its edge, and the logo goes up to make room for a few whole sentences about the game. The rest of the row steps back a little. No tile changes its size in the layout.
- Up and Down land on the tile nearest the column focus came from.
- Behind everything, with Dynamic Background on (the default), the focused game's art frosted to an even dark and drifting very slowly. Off, two soft rosy charcoal lights that wander over black (`TVAmbient`). A new picture fades in over the old one, which stays fully drawn underneath, so the screen never dims and brightens on each move.
- The tab bar is the system's own glass. `TabBarLight` adds the two lights to the open tab.

### The game page (approved "take 5")

- Opens out of the tile it came from, with the text living inside the art (motion in 08).
- Left column, from the top: hours left, publisher, title, a genre line such as "Action, Adventure, RPG" (no store name in it), then quality badges, then two lines of description, then the button row.
- Quality badges after the genres are the one place badges are allowed: rounded rects with a 7 pt radius, 0.2 white fill, 19 pt bold text with 0.6 tracking, reading for example "1440p" and "120 FPS". 20 pt before the first, 12 pt between. They state the stream quality, not a status, and they sit on the text column, not on the art.
- The button row starts as one glass drop and splits into Play and a settings button.
- A two line caption sits 42 pt after the settings button, centred on the row: "Played yesterday" (25 pt semibold, 0.88 white) and "142 hours on Steam" (23 pt medium, 0.55 white), with the real hours and launcher.
- The right side of the first screen stays empty for the art. The old right hand stats row was removed, and "Auto" was dropped.
- Lower sections are tucked until focus reaches the section above them.
- Earlier rejected versions: Play placed too high, too much empty space, pills for stream details, Play appearing before the open animation and lingering during close.

### Settings

- The same pages, order and words as the PC: Stream, Sound, While Playing and DLSS, then Controllers, then Appearance, Playtime and About. Icon and name only; the groups are set apart by space, without headings.
- At the foot of the list: the hours left over a bar (amber under a tenth), the account with its picture and plan, and Sign Out, last and red only under focus.
- Each group of rows lies on one quiet surface. A row is the white platter under focus and nothing at rest. On and off is a switch. A row has a second line only where its name can't say enough.
- One platter for the whole list (`tvPlatterList`, `TVGlide.swift`): it goes along with focus behind the rows. A row outside such a list brings its own.
- Stream starts with Mode: Balanced, Cinematic, Competitive and Data Saver, then the player's own profiles, then Custom once something is changed by hand (`StreamProfiles`). A mode only sets the same settings a person could.
- Playtime has the PC's parts in the television's form: the month at a glance over a bar, then By Day or By Game, each one list that goes on as focus comes down it. It has no pages to turn. A game played several times in a day unfolds its sessions under its row, and the rows below move along with their edge. Nothing on the page slides sideways: lists that did carried their surfaces out over its edge.
- Selected choices are a brighter fill. No outlines.
- A picture for the account is chosen from the art of the player's own games, since it needs no other device. It is swapped once it is in memory, so every place that shows it changes in the same frame.
- The About page has its own layout and shows only what matters: the app, the build, the display and the decoders. Advanced and diagnostic detail lives on the Debug page, which opens from About (stream stats, connection and server info, codec support, HDMI chain).
- The background is the app's own, held back so that long lists are read on something quiet. The earlier light in smoke, for Settings alone, is gone: one background for the whole app.
- Another page's rows come in one after another out of a blur, and the page before makes way.

### In stream

- The menu (`StreamMenu.swift`) has the PC's form: a column on the left with six tabs (Game, Stream, Sound, Stats, Controls, Overlay), the page of the open one, and a foot for what ends or changes the stream. It opens on Resume. The game beside it is not dimmed or blurred.
- Moving along the tabs turns the page. Up from anywhere in a page comes to its own tab, so only that tab can take focus until the bar has it. The shoulder buttons turn pages from anywhere. Back closes the menu, and on a page inside Overlay it goes back one step.
- The panes are glass and the rows on them are not: glass on glass turns flat grey. The row with focus is a white platter that comes a little closer.
- A slider is one row. Left and Right move it by a fortieth of its way, Up and Down leave it. It must also be registered with `LinkNavigator`, which moves focus itself.
- A change of resolution, frame rate or bitrate waits for one button at the foot, so the stream reconnects once.
- End Game is plain until it has focus, then its words are a calm red. On PC it also rises under focus as Cancel beside it does, and no light comes into its glass. `#ff453a` was too much.
- The Overlay page has the picture spring back into a frame beside the menu, never under it (`StreamController.frame`).
- Stats (`StreamStats.swift`) come as one line (rate, latency, loss) or as a list with the name left and the value right: the connection, the picture, the rig. A value is amber or red only when it can be felt (`StreamTrouble`), and then one sentence says what that means. Rigs go by the card people know, "RTX 4080", never "4080h / L40S" (`RigName`).
- The waiting screen has a plain bar (`WaitProgress`), which never stands still and never turns back, and a ring that turns evenly beside the message.
- The low frame rate notice: not in a game's first 10 minutes, at most once a minute, one natural sentence, then it animates out.
- Ending a game always asks first (`.endSessionConfirmation`), with Cancel focused first and Back cancelling.

## DESIGN-SYSTEM.md rules that are superseded

- Rule 6 (no badges on artwork) still holds for artwork. The game page's quality badges are an approved exception because they sit in the text column.
- Rule 7 (quiet motion: no stagger, no blur in, only native focus motion) was relaxed by approved designs: the game page's chained springs and lag blur, the lights in a tile's edge, the wandering background, the opening, and the Settings page row arrival. Its spirit still applies everywhere else: no decorative motion, and Reduce Motion removes all of it.
- Rule 1's system focus effect was replaced on game tiles by `TVGameTile`'s own lift and lights.

When you change an approved design, update this file and DESIGN-SYSTEM.md together so they never disagree.
