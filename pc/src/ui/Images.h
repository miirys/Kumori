#pragma once

#include <QQmlNetworkAccessManagerFactory>
#include <QQuickImageProvider>

class QQmlEngine;

namespace kumori {

// Pictures the interface asks for by name:
//   image://frost/<address>   a game's art, small and blurred, for the background
//   image://qr/<text>         a QR code
//   image://art/<shape>/<n>   made-up art, for screenshots and tests
// Everything else comes from the network, through a cache on disk.
void installImages(QQmlEngine* engine);

} // namespace kumori
