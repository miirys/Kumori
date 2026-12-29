#pragma once

#include <QQmlNetworkAccessManagerFactory>
#include <QQuickImageProvider>

class QQmlEngine;

namespace kumori {

// Pictures the interface asks for by name:
//   image://frost/<address>   a game's art, small and blurred, for the background
//   image://logo/<address>    a game's logo, cut to what is drawn, no larger than a tile as wide as asked for needs it
//   image://qr/<text>         a QR code
//   image://art/<shape>/<n>   made-up art, for screenshots and tests
// Everything else comes from the network, through a cache on disk.
void installImages(QQmlEngine* engine);

} // namespace kumori
