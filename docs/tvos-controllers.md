# Controllers on Apple TV

Kumori can use any controller that tvOS recognises as a game controller:

- Xbox Wireless Controller
- PlayStation DualSense and DualShock 4
- Nintendo Switch Pro Controller
- The 8BitDo models on [8BitDo's Apple list](https://www.8bitdo.com/apple/)

Check the exact model name before you buy one. Similar names can behave very differently: the 8BitDo Ultimate 2 Wireless is on the Apple list, and the Ultimate 2C is not.

## Pair a controller

1. Update the controller's firmware if its maker offers an update.
2. Turn off any nearby console, computer or phone it might connect to instead.
3. Put the controller in pairing mode. On Xbox, hold the pair button. On PlayStation, hold Create (or Share) and PS.
4. On the Apple TV, open Settings, then Remotes and Devices, then Bluetooth, and choose the controller.
5. In Kumori, open Settings, then Controllers. The controller is listed there, and Input Test shows each button, stick and trigger as you use it.

## If it doesn't work

| What Kumori's Controllers page shows | What it means |
|---|---|
| Full controller | It works. If one game ignores it, check that game's own controller settings. |
| Limited, or Not readable | tvOS passes on only a few buttons or none. Games won't get the sticks and triggers. |
| Nothing, though the Apple TV's Bluetooth settings say it is connected | tvOS paired it but doesn't accept it as a game controller, so no Apple TV app can use it. |
| Nothing, and it isn't in the Bluetooth settings | It didn't pair. Charge it and try again. |

The 8BitDo Ultimate 2C Wireless is in the third group. It pairs, but tvOS refuses it because it isn't made for Apple devices.

A controller that tvOS refuses can still work through Kumori Link, which reads it on an Android box and sends its input to the Apple TV.

## In a game

- Hold Menu to open the Kumori menu. A short press is the game's Start button.
- On the Siri Remote, Back opens the menu.
- Click both sticks to turn mouse mode on or off, for launchers that only take a mouse. The left stick moves the pointer, the right stick scrolls, A is a left click, B is a right click and X is a middle click.
- Up to four controllers can play. Each one keeps its player number when another one leaves.
- Without a controller, the Siri Remote works for simple games. The edges of the clickpad are the D-pad, a press in the centre is A, and Play/Pause is B.

If a game doesn't react, open the Kumori menu, set Stats to Detailed and look under Input. "Waiting" means GeForce NOW isn't ready for input yet. "Refused" with a number means some input isn't getting through.
