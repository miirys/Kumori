#pragma once

#include <QObject>
#include <QQmlNetworkAccessManagerFactory>
#include <QQuickImageProvider>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;

namespace kumori {

// Pictures the interface asks for by name:
//   image://tile/<address>    a game's art, as large as a tile as wide as asked for needs it
//   image://frost/<address>   a game's art, small and blurred, for the background
//   image://logo/<address>    a game's logo, cut to what is drawn, no larger than a tile as wide as asked for needs it
//   image://qr/<text>         a QR code
//   image://art/<shape>/<n>   made-up art, for screenshots and tests
// Everything else comes from the network, through a cache on disk. What is on disk stays below 440 MB in all.
void installImages(QQmlEngine* engine);

class Artwork : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;
    // Of the tiles and logos still to be fetched this one is needed next, since it is on screen now, or
    // it has gone past and can wait.
    Q_INVOKABLE static void first(const QString& source, bool on = true);
};

} // namespace kumori
