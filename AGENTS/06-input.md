# 06. Input: controllers, the Siri Remote, mouse and keyboard, rumble, Kumori Link

Player facing controller help is in `docs/tvos-controllers.md`. The Link wire format is in `docs/kumori-link-protocol.md`. This file is about how the code works and what went wrong.

## Where the code is

- `Stream/Gamepads.swift`: watches GameController, owns the timers, feeds `PadLogic`, sends reports. Main queue only.
- `Stream/PadLogic.swift`: the decisions, with no GameController or network, so they are tested in `tvos/InputTests` on any machine. Slots, the Menu gesture, held button suppression, who owns input, dead zones, report routing.
- `Stream/InputEncoder.swift`: builds the binary input packets.
- `Stream/PadRumble.swift`: drives controller motors from the game's rumble.
- `Stream/ControllerCenter.swift`: lists controllers for the Controllers page. It only watches.
- `Stream/KumoriLink.swift`, `LinkNavigator.swift`, `LinkBack.swift`: the Apple TV side of Kumori Link.
- `android/link`: the Kumori Link app on Android.

## Getting a gamepad to work in the game at all

A controller that tvOS reads perfectly can still do nothing in the game. Three things were missing at first, and all three are needed:

1. Register the pad. The server only reads a pad after a neutral report on the ordered input channel (`input_channel_v1`, framed as a single lone event) announces it. Send that first, before any state, and again whenever a pad comes or goes. Release a pad that leaves under the old bitmap first, so a held button cannot stick.
2. Set both bits per slot in the connected bitmap. Each slot is two bits: the slot itself (connected) and slot plus 8 (an XInput pad). One controller is 0x0101, not 0x0001. Without the second bit, the rig accepts the packet and silently drops it.
3. Ask for a gamepad in the session request: `availableSupportedControllers: [2]`, `preferredController: 2`, `appLaunchMode: 2` (see 04).

Also:

- Send the idle keepalive every 100 ms, as OpenNOW does.
- Report sequence numbers must keep counting across reconnects of the input channel. Restarting at 1 made the rig drop every report after a reconnect. `InputEncoder` has a reset for a new slot, but it is not used mid stream.
- From input protocol version 3, each record is wrapped with a microsecond timestamp and a framing byte. Before version 3 records are sent bare. The version comes from the server's first message on the input channel; wait for it.
- Use the unordered channel for normal reports (a late report is useless), and the ordered one only when the unordered one is not open.
- Keep counters of reports sent, sent ordered, sent before the server said hello, and refused. They are shown in the stats line and `/input`, and they tell "the pad never reached Kumori" apart from "Kumori sent it and the game ignored it".

Wire values: sticks are signed 16 bit (minus 32768 to 32767) with up positive, triggers 0 to 255, buttons as XInput bits. Map full left to exactly minus 32768; a symmetric multiply by 32767 never reaches it. Anything that is not a number counts as centre.

## Slots

Four player slots. A controller keeps its slot as long as it stays connected, and a new one takes the lowest free slot. Player 2 stays player 2 when player 1 drops out. An early version rebuilt slots from the current controller order on every change and sent no neutral report for the pad that left, which left sticks held and reshuffled players.

## The Menu button

- A short tap of Menu is the game's Start button (pressed, then released after 0.1 s).
- Holding Menu for 0.6 s opens Kumori's menu, and the game never sees Start. An early version sent Start as soon as Menu went down, so most games opened their own pause menu underneath Kumori's.
- A press that began while Kumori's menu was open belongs to the menu, even if the menu has closed by the time it is released.
- Buttons held at the moment the game gets control back are kept from the game until released. Without this, the A that pressed Resume or the B that closed the menu reached the game as a fresh press.
- On the Siri Remote, Back opens the menu. The TV or Home button always works as normal.
- The in stream menu must always open with something focused. With nothing focused, Back travels up the responder chain and sends the app to the Home screen.

## Dead zones and drift

- A resting stick is never exactly centred, and the leftover tilt reached the rig as real input: the camera crept on its own. The game path uses a radial dead zone of 10 percent. Radial means the two axes are judged by their combined length, so diagonals are not flattened and the stick does not snap to an axis. Travel past the zone is rescaled so full tilt still reaches the ends.
- Do not cap the stick vector to the unit circle. A pad with a square gate reports about (1, 1) in a corner, and capping cut a full diagonal to 70 percent per axis. Clamp each axis instead.
- The player can set the zone from 0 to 25 percent in the in-game menu (`Settings.deadZone`), and it applies at once.
- Kumori Link trims at the box too. Both zones only pull toward centre, so a larger one simply wins.

## The Siri Remote as a pad

With no game controller, the Siri Remote acts as a simple pad: clickpad edges are the d-pad, a centre click is A, Play/Pause is B. With `reportsAbsoluteDpadValues` off, the d-pad only moves while a thumb slides on the surface, so a click on the ring's edge could read as A. Check ring clicks on hardware when touching this.

## Mouse and keyboard

- Clicking both sticks in (L3 and R3 together) toggles mouse mode, for launchers that only take a mouse. Left stick moves the pointer, right stick scrolls, A is left click, B right click, X middle click. The game sees the pad at rest while mouse mode is on.
- The mouse and key records are the same ones the desktop app sends (`desktop/app/js/input.js`). Unlike the gamepad record, their fields after the type are big endian. A wheel notch is 120. Buttons are 1 left, 2 middle, 3 right. Keys are Windows virtual key codes with modifier bits.
- On the native route, mouse input goes on the native control channel (see 05).
- `UI/StreamKeyboard.swift` is the on screen keyboard for typing into the game. `Launch/KeyText.swift` turns text into key presses, with tests.

## Mouse and keyboard on the PC app (`pc/src/input`)

The pointer on screen is always the system's own. The rig only decides what it looks like and when it is locked for mouse-look, so it moves at the mouse's rate and never waits for a frame.

- `StreamInput` is what the stream page talks to. `InputCore` holds every decision and knows no windowing system. `WaylandInput`, `X11Input` and `WindowsInput` read the devices. `CursorProtocol` reads the rig's pointer messages, `InputRecords` writes what the rig hears.
- All of it runs on one thread of its own (`InputThread`). Do not call the interface from it, and do not make it wait for the interface.
- Lock the pointer the moment the game hides it, also while a button is held. Waiting for the button to come up breaks turning the camera with the right button, which is how many games do it.
- One exception is a drop. When the rig hides its pointer within a second of the player letting go of something dragged, the pointer stays up for a second at most and its movement goes out as mouse-look. A gap is then never seen, and real mouse-look still works. A key or another button ends the exception.
- The other is a short gap. A launcher on a real rig hid its pointer six times while it started, for about half a second each and with the mouse at rest. The pointer stays up for 0.7 seconds in the same way, unless a button or a key is held, or a key or a button other than the left went down or up within the last second. A left click starts launchers and mouse-look alike, so within a second of one the pointer is let go of as soon as the mouse has moved 24 pixels. Only a game that starts mouse-look by itself shows the pointer for the whole 0.7 seconds.
- The rig sends each pointer image once and names only its number later. The first ones come before the first picture, so both routes keep them in a `CursorInbox` until somebody listens. An image that cannot be read, or a number never heard of, becomes the arrow and is written to the log. A native rig is told to paint the unreadable one itself, again each time its number comes up. Never leave the pointer before it up.
- In mouse-look, send the mouse's own counts, before the desktop's acceleration. Otherwise the desktop and the game both accelerate.
- Positions are sent in the stream's own pixels, so the tip of the pointer is exactly where the game sees it.
- A click carries its position first, on the ordered channel. A native rig also gets the last position again there once the mouse rests, because the lane for movement may lose it.
- Wayland: this reads on its own event queue beside Qt's, over Qt's connection. A pointer that comes back at a new place needs `wp_pointer_warp_v1`, or a position hint that only counts from the window's next frame.
- Wayland pointer images have whole sizes in interface pixels. At 125 or 150 percent the image gets an empty border that makes its size and hotspot come out even. Without it the compositor blurs it.
- X11: movement comes from XInput raw events. A pointer inside XWayland is only locked when it is hidden and then moved by the program.
- Windows: movement, buttons and keys come from raw input, on a hidden window of the input thread's own. The app's window answers for the pointer's picture (`WM_SETCURSOR`), the wheel and the lock keys. Raw input is read in blocks (`GetRawInputBuffer`), so nothing else may take `WM_INPUT` out of the queue.
- Windows: the pointer is locked by holding it to one dot in the middle of the picture. Alt+Tab, the Windows key and the like are only kept from the desktop when the player asked for it, by a keyboard hook that is there for no longer than that.
- Windows: Qt puts up its own pointer the moment it is told to, so ours is set again right behind it on the same thread, before anything is drawn. The rig may send pointers as Windows icons, which Qt only reads with its `qico` plugin; the installer has to carry it.
- Windows: Alt+F4 closes a window by itself. While the game has the keyboard that is held back, or ending a game would close the app as well.
- Windows: keys are told apart by their place, as Linux numbers them (`PlaceCodes.h`), so that one table in `Keys.cpp` serves every system.
- Qt sends nothing when it believes its arrow is already up. Put the arrow back first, then hand over to Qt, or the game's pointer stays over the menu.
- Qt hears each key too. `StreamInput` holds back every key that went to the game or was a shortcut, so the G of Ctrl+G does not also press something in the menu it opened.

- `keyboardLayout()` in `KeyboardLayout.h` gives the player's layout as GeForce NOW names it, for the session request. It takes the active layout's name from the keymap and looks it up in the system's own list (libxkbregistry). The names are NVIDIA's and some are odd: Spanish is `es-ES_tradnl`, a Japanese 106 key board is `ja-106`. NVIDIA has none for Dvorak, Colemak, Bepo or Neo, so those get their language's normal layout.

To try it without a stream, build and run the `pointer_lab` target. It opens a window with a pretend rig and takes commands on standard input; the top of `pc/tests/pointer_lab.cpp` lists them. `input_test` holds the byte sequences and the rules above.

Checked with the pretend rig on KWin, sway, Xvfb and XWayland, at 100, 125, 150 and 200 percent. The Windows input has been checked the same way in Wine only. A first session on a real rig found the two pointer bugs in 10; the fixes have not been back to one. Not yet checked on GNOME's compositor, or with a physical mouse on Linux.

## Rumble

The game's rumble comes back on both routes, and the rig only sends it after being asked, with input type 13:

- Native streams ask for it when input opens and get control command 0x010b (`NvstHapticEvent`).
- The WebRTC route asks on the ordered input channel and expects the same records there (`RumbleMessage` in `PadLogic.swift`). The message has not been seen on a real stream yet, so it is only taken when every length in it adds up. The log says "rumble asked for" when input opens and "rumble from the game on the input channel" when the first one arrives. Any other message is logged as hex, up to six a stream. If a rumbling game at 1080p60 shows only hex lines, the format is in them.

`PadRumble` works the motors on a queue of its own, because starting a haptic engine waits for the controller. A pad that reports separate motor handles (Xbox, DualSense) gets the heavy motor on the left and the light one on the right, as a console does; others get the stronger of the two. Vibration in the in-game menu (full, half or off) scales both, and Off stops what is running. Motors stop after the event's duration unless the game sends another, and stop at once when the stream ends or the pad leaves.

## Controllers tvOS refuses

tvOS only hands apps the controllers on Apple's supported list. The 8BitDo Ultimate 2C is an example: it pairs over Bluetooth, and the kernel then logs "Un-authenticated game controller device attached" and never gives it to any app. No app can read Bluetooth HID devices itself. Do not spend time trying to make such a pad work inside the tvOS app. Kumori Link exists for this case.

## Kumori Link

Kumori Link is a small Android app that reads controllers on an Android TV box (USB or Bluetooth) and sends their state to Kumori on the Apple TV over the local network. Protocol summary (full detail in `docs/kumori-link-protocol.md`): UDP port 47820, found by Bonjour as `_kumorilink._udp`, a small log page over HTTP on 47821, packets HELLO, INFO, STATE, PING, PONG, BYE and RUMBLE, each with a 4 byte header.

Lessons on the Android side:

- Android only gives controller input to the app in front, so Link must stay open while playing.
- The 8BitDo 2.4G dongle needed a userspace USB driver with the Xbox 360 style handshake, because the box's old kernel did not know its USB id.
- Learn each stick's rest point and apply an 8 percent radial dead zone at the box.
- Always send the newest state. Never queue states; a queue turns into lag. `Outbox.kt` decides what goes out and when: a button at once, sticks at most every 4 ms, and the newest state again after 4, 10, 20, 40, 80 and 150 ms. It has no Android in it, and `OutboxTest` runs it against a network that loses one packet in five.
- Every STATE lists the button states before it, so a tap whose packets were lost can still be given to the game. Kumori on Apple TV before 2.0 ignores the list.
- Reading a controller makes no garbage. Keep it that way: a collection in the middle of a game is a late press.
- A controller read over USB is sent from the USB thread. Only the drawing goes through the main thread.
- Network lookups once ran on every packet and caused stutter. Run them every few seconds instead.
- A packet shorter than the 4 byte header crashed the app. Check lengths before reading any field, on both ends.
- Handle packets in the order they arrive. Jumping the queue once let a rumble overtake the stop that followed it.
- Motors run on their own thread (`Motors.kt`). A slow controller must not hold up input.
- A replaced Apple TV keeps saying HELLO. It only gets the box back when the new one is done, or the two swap it every second.
- The relay outlives one screen: a second copy of the activity can start before the first is destroyed. Only the owner may stop it.
- When the app loses focus, let go of every button. Android sends no release to a window that isn't in front.
- A HID descriptor can hold a mouse or a keyboard beside the pad. `HidGamepad.parse` skips those collections, or a mouse's X and Y become the left stick.
- Never claim a USB HID device Android already reads. Nothing gives it back to the kernel, so a mouse or headset stays dead until it is plugged in again.
- Format numbers with `String.plain`, not `format`. `format` follows the box's language and wrote "2,4 ms". Never put a device name in the format string itself: a percent sign in it crashes.
- With no Apple TV listening, nothing ticks and the Wi-Fi lock is released.

Lessons on the tvOS side:

- tvOS only lets controllers it knows move focus. A relayed controller is not one of them, so `LinkNavigator` does the focus engine's job: it collects every focus item in the window with its frame, picks the nearest item in the pressed direction (straight up and down, items that overlap sideways win over closer ones that do not), and focuses it through a focus request the engine accepts. Arrow events sent through `UIApplication.sendEvent` are only a fallback, for cases like leaving a tab bar.
- Walk only the screen on top. Walking the screens underneath (Home under a game page, the app under the stream) sent focus to hidden buttons and made held presses slow.
- A selects the focused item through its accessibility action. For a game card, A runs that card's own action, so it opens exactly the focused card, not an overlapping neighbour while cards are still resizing. This was a real bug.
- B goes back. Use `.onBack(perform:)` from `LinkBack.swift` on every screen instead of `.onExitCommand`, so a Link controller's B works the same as the remote's Back.
- B on the root screen must not close the app.
- Held directions repeat with the Siri Remote's rhythm: a pause, then steady steps. A held direction waits for a move still in progress instead of piling up moves.
- A stick springing back past centre once read as a flick the other way. A rebound right after a release is ignored.
- The box resends everything every 500 ms. If nothing is heard for longer while a direction is held, the release was lost; stop.
- A held stick counts as released only once it falls well inside the tilt threshold, so a stick hovering at the edge does not flicker.
- tvOS does not restart its screen saver countdown for relayed input, so each Link input holds the screen awake for 30 seconds (`Awake.swift`). It also does not play the focus tick, so `FocusClick` plays one. Its audio engine rests 10 seconds after the last sound.
- HELLO goes out only once the connection is ready, and a connection that hears nothing for 8 seconds is replaced. The status changes only on what is heard, so replacing it doesn't flicker.
- When the lead controller leaves, the next one takes over the screens with whatever it holds counted as already pressed.
- The game owns a relayed controller from the first picture, not from the moment the rig plays. Until then the waiting screen's Cancel needs it.
- When the game lets go of input, count what was held before the newest report as already pressed. A button that is new in that report is a real press.
- A relayed controller that finds all four players taken waits, and joins when one leaves.
- An alert sits over the screen that asked for it. B cancels the alert, not the screen underneath.
