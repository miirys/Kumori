{
  lib,
  stdenv,
  cmake,
  ninja,
  pkg-config,
  wayland-scanner,
  addDriverRunpath,
  qt6,
  qt6Packages,
  ffmpeg-headless,
  sdl3,
  libdatachannel,
  libjuice,
  usrsctp,
  srtp,
  openssl,
  libopus,
  qrencode,
  wayland,
  wayland-protocols,
  libxkbcommon,
  libva,
  libdrm,
  libGL,
  libx11,
  libxi,
  libxcursor,
  nv-codec-headers-12,
  intel-media-driver,
  intel-vaapi-driver,
  commit ? "",
}:

let
  # Built with its own small ICE library instead of GNOME's, so no second event loop comes along.
  webrtc = libdatachannel.overrideAttrs (old: {
    cmakeFlags = lib.remove "-DUSE_NICE=ON" old.cmakeFlags;
    buildInputs = builtins.filter (p: (p.pname or "") != "libnice") old.buildInputs ++ [ libjuice ];
  });
  # libva looks where NixOS keeps the drivers. A computer that has none set up there still gets the
  # two for Intel graphics, old and new, because without one the processor decodes every picture.
  drivers = lib.concatStringsSep ":" (
    [ "/run/opengl-driver/lib/dri" "/usr/lib/dri" "/usr/lib64/dri" "/usr/lib/${stdenv.hostPlatform.parsed.cpu.name}-linux-gnu/dri" ]
    ++ lib.optionals stdenv.hostPlatform.isx86_64 [
      "${intel-media-driver}/lib/dri"
      "${intel-vaapi-driver}/lib/dri"
    ]
  );
in
stdenv.mkDerivation {
  pname = "kumori";
  version = "2.1.2";

  src = lib.fileset.toSource {
    root = ./..;
    fileset = lib.fileset.unions [
      ../CMakeLists.txt
      ../src
      ../qml
      ../shaders
      ../assets
      ../tests
      ./app.kumori.KumoriPreview.desktop
      ./app.kumori.KumoriPreview.metainfo.xml
    ];
  };

  nativeBuildInputs = [
    cmake
    ninja
    pkg-config
    wayland-scanner
    addDriverRunpath
    qt6.wrapQtAppsHook
    qt6.qtshadertools
  ];

  buildInputs = [
    qt6.qtbase
    qt6.qtdeclarative
    qt6.qtsvg
    qt6.qtimageformats
    qt6.qtwebsockets
    qt6.qtwayland
    qt6Packages.qtkeychain
    qt6Packages.qcoro
    ffmpeg-headless
    sdl3
    webrtc
    usrsctp
    srtp
    openssl
    libopus
    qrencode
    wayland
    wayland-protocols
    libxkbcommon
    libva
    libdrm
    libGL
    libx11
    libxi
    libxcursor
    nv-codec-headers-12
  ];

  cmakeFlags = [ (lib.cmakeFeature "KUMORI_COMMIT" commit) ];

  doCheck = true;
  preCheck = "export QT_QPA_PLATFORM=offscreen QT_PLUGIN_PATH=${qt6.qtbase}/${qt6.qtbase.qtPluginPrefix}";

  qtWrapperArgs = [ "--suffix LIBVA_DRIVERS_PATH : ${drivers}" ];

  # NVIDIA's decoder is loaded by name from wherever the system's driver is.
  postFixup = "addDriverRunpath $out/bin/.kumori-wrapped";

  meta = {
    description = "Unofficial GeForce NOW client";
    homepage = "https://github.com/miirys/Kumori";
    license = lib.licenses.mit;
    mainProgram = "kumori";
    platforms = [ "x86_64-linux" "aarch64-linux" ];
  };
}
