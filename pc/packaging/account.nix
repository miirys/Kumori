# The helper that reads playtime from every device off NVIDIA's own page, for Kumori to ask over D-Bus.
# Apart from Kumori itself, because it brings a web engine along.
{
  lib,
  stdenvNoCC,
  python3,
  glib,
  qt6,
}:

stdenvNoCC.mkDerivation {
  pname = "kumori-account";
  version = "2.0.0";

  src = lib.fileset.toSource {
    root = ./..;
    fileset = lib.fileset.unions [ ../account ../assets/fonts ../assets/kumori-wordmark.svg ];
  };

  nativeBuildInputs = [ qt6.wrapQtAppsHook ];
  buildInputs = [
    (python3.withPackages (p: [ p.pygobject3 ]))
    qt6.qtbase
    qt6.qtdeclarative
    qt6.qtsvg
    qt6.qtwayland
    qt6.qtwebengine
  ];
  dontWrapQtApps = true;

  installPhase = ''
    to=$out/share/kumori-account
    mkdir -p $to/assets/fonts $to/account $out/share/dbus-1/services
    cp assets/kumori-wordmark.svg $to/assets/
    cp assets/fonts/Kumori*.ttf $to/assets/fonts/
    cp account/Account.qml account/*.js account/*.css account/kumori-account $to/account/
    substitute account/app.kumori.Kumori.Account.service $out/share/dbus-1/services/app.kumori.Kumori.Account.service --subst-var-by HERE $to
  '';
  postFixup = ''
    makeQtWrapper ${lib.getExe' qt6.qtdeclarative "qml"} $out/libexec/qml6
    wrapProgram $out/share/kumori-account/account/kumori-account \
      --prefix PATH : $out/libexec --prefix GI_TYPELIB_PATH : ${glib.out}/lib/girepository-1.0
  '';

  meta = {
    description = "Reads GeForce NOW playtime for Kumori";
    homepage = "https://github.com/miirys/Kumori";
    license = lib.licenses.mit;
    platforms = lib.platforms.linux;
  };
}
