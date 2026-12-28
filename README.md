<p align="center">
  <img src="assets/banner.png" width="100%" alt="Kumori">
</p>

<p align="center">
  <a href="https://github.com/miirys/Kumori/releases/latest"><img src="https://img.shields.io/github/v/release/miirys/Kumori?style=for-the-badge&color=F27BA6&labelColor=16111B" alt="Release"></a>
  <a href="https://github.com/miirys/Kumori/releases"><img src="https://img.shields.io/github/downloads/miirys/Kumori/total?style=for-the-badge&color=F27BA6&labelColor=16111B" alt="Downloads"></a>
  <a href="https://github.com/miirys/Kumori/actions/workflows/android.yml"><img src="https://img.shields.io/github/actions/workflow/status/miirys/Kumori/android.yml?branch=main&style=for-the-badge&label=android&labelColor=16111B" alt="Android build"></a>
  <a href="https://github.com/miirys/Kumori/actions/workflows/tvos.yml"><img src="https://img.shields.io/github/actions/workflow/status/miirys/Kumori/tvos.yml?branch=main&style=for-the-badge&label=apple%20tv&labelColor=16111B" alt="Apple TV build"></a>
  <a href="https://github.com/miirys/Kumori/stargazers"><img src="https://img.shields.io/github/stars/miirys/Kumori?style=for-the-badge&color=F27BA6&labelColor=16111B" alt="Stars"></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/miirys/Kumori?style=for-the-badge&color=F27BA6&labelColor=16111B" alt="License"></a>
</p>

Kumori is an unofficial GeForce NOW client for Apple TV. There are also desktop apps for Linux and Windows.

It is not made by or affiliated with NVIDIA. You need your own GeForce NOW account.

## What it does

On Apple TV:

- Plays your GeForce NOW library with a controller or the Siri Remote
- Streams at up to 4K at 60 fps, or 1440p at 120 fps, depending on your membership and TV
- Stream modes, profiles of your own and every DLSS preset
- Shows your playtime, and can end a session you walked away from
- Takes controllers plugged into an Android box, through Kumori Link

On Linux and Windows:

- Mouse and keyboard, or a controller for all of it, with larger tiles on a television
- Stream modes, profiles of your own, every DLSS preset, and HDR where the display has it
- Your playtime by day and by game
- Game filters over the stream, such as sharpening and colour, with profiles you can share as text
- Keeps the graphics settings you change in a game, or starts from NVIDIA's each time
- A mouse pointer drawn on your own computer, so it moves without stream delay

## Install

Get the files from the [latest release](https://github.com/miirys/Kumori/releases/latest).

**Apple TV:** sideload the IPA. It isn't signed, and it needs tvOS 17 or newer. See [which controllers work](docs/tvos-controllers.md).

**Kumori Link:** install `KumoriLink-*.apk` with adb or a file manager on an Android box on the same network as the Apple TV. Controllers plugged into the box then play on the Apple TV, and on streams above 1080p or 60 fps they get the game's rumble too. The [protocol](docs/kumori-link-protocol.md) is documented.

**Android TV:** this app is no longer developed. Its last release is [1.2.1](https://github.com/miirys/Kumori/releases/tag/v1.2.1).

**Windows 10 and 11:** run the setup file, or unpack the zip and run `kumori.exe`. The build is not signed, so SmartScreen asks once: choose More info, then Run anyway.

**NixOS:** add the flake and turn it on. This also sets up graphics acceleration and controllers.

```nix
{
  inputs.kumori.url = "github:miirys/Kumori/v2.0.0";
  # in your system's modules:
  #   inputs.kumori.nixosModules.default
  #   { programs.kumori.enable = true; }
}
```

Playtime from your other devices is read from NVIDIA's own page by a small helper, which needs a web engine: `programs.kumori.accountPlaytime = true;` adds it. On other distributions, `pc/account/install.sh` does.

With Home Manager, use `homeModules.default` instead. To try it once: `nix run github:miirys/Kumori/v2.0.0`.

**Other Linux distributions:** `flatpak install --user Kumori-*-linux-x86_64.flatpak`. A coding agent can do all of it for you: give it [this prompt](pc/packaging/linux-setup-prompt.md).

The app in [`pc/`](pc) is the Apple TV app remade for a computer, with a native mouse pointer, hardware decoding, and streams up to 4K. It took the place of the old one in `desktop/`, whose last release is [1.2.1](https://github.com/miirys/Kumori/releases/tag/v1.2.1).

## Build

Apple TV needs a Mac with Xcode 26 and its Metal toolchain, and [XcodeGen](https://github.com/yonaskolb/XcodeGen). The first command builds the libraries the native stream uses. It is slow, but you only run it once.

```
python3 tvos/scripts/build-nvst-libs.py
cd tvos
xcodegen
open Kumori.xcodeproj
```

Android needs JDK 17, the Android SDK with NDK 27.2.12479018 and CMake 3.22.1, and Rust.

```
rustup target add aarch64-linux-android armv7-linux-androideabi
cd android
python3 scripts/build_nvst.py
./gradlew :app:assembleRelease
```

`build_nvst.py` builds the native library that 4K streams use. It finds the NDK through `ANDROID_HOME` or `local.properties`; pass the NDK path as the first argument if it is somewhere else. The Gradle release build stops if the library is missing.

The Linux and Windows app needs [Nix](https://nixos.org), or the libraries that `pc/CMakeLists.txt` looks for.

```
cd pc
nix develop
cmake -S . -B build -G Ninja && ninja -C build
build/kumori
```

On Windows it builds with [MSYS2](https://www.msys2.org); the top of `pc/packaging/windows/setup.sh` has the commands.

The older Linux and Windows app needs Node 22.

```
cd desktop
npm ci
npm start
npm run dist:linux   # or dist:win, on Windows
```

`npm test` checks the protocol code. `npm run e2e` runs the whole app against a simulated rig.

## License

MIT, see [LICENSE](LICENSE). Third-party code is listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
