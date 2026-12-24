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
- Shows your playtime, and can end a session you walked away from
- Takes controllers plugged into an Android box, through Kumori Link

On Linux and Windows:

- Mouse and keyboard, or a gamepad layout with larger tiles
- A mouse pointer drawn on your own computer, so it moves without stream delay

## Install

Get the files from the [latest release](https://github.com/miirys/Kumori/releases/latest).

**Apple TV:** sideload the IPA. It isn't signed, and it needs tvOS 17 or newer. See [which controllers work](docs/tvos-controllers.md).

**Kumori Link:** install `KumoriLink-*.apk` with adb or a file manager on an Android box on the same network as the Apple TV. Controllers plugged into the box then play on the Apple TV, and on streams above 1080p or 60 fps they get the game's rumble too. The [protocol](docs/kumori-link-protocol.md) is documented.

**Android TV:** this app is no longer developed. Its last release is [1.2.1](https://github.com/miirys/Kumori/releases/tag/v1.2.1).

**Windows:** run the setup file, or unpack the zip and run `Kumori.exe`. The build is not signed, so SmartScreen warns you once. Choose More info, then Run anyway.

**Linux:** `chmod +x Kumori-*.AppImage` and run it, or unpack the tar.gz and run `kumori`. The AppImage needs FUSE 2 (`libfuse2`).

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

Linux and Windows need Node 22.

```
cd desktop
npm ci
npm start
npm run dist:linux   # or dist:win, on Windows
```

`npm test` checks the protocol code. `npm run e2e` runs the whole app against a simulated rig.

## License

MIT, see [LICENSE](LICENSE). Third-party code is listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
