#pragma once

#include "stream/Engine.h"
#include "stream/media/Hardware.h"
#include "stream/nvst/Deal.h"

#include <QByteArray>

// The two texts the native route's handshake turns on: what the rig describes and what Kumori
// announces back.
namespace kumori::nvst {

struct Described {
    QByteArray video;         // what to ask for to get the pictures
    QByteArray pingVersion;
    std::string user, password; // the rig's
    std::string fingerprint;
    Bytes key;                // 32 bytes, if the rig chose one
    std::uint32_t keyId = 0;
    int tag = 8;              // bytes of proof on each packet
    bool knownLock = true;    // false when it wants a cipher Kumori does not have for pictures
    bool play = true;
    QList<AudioLayout> surround;
    bool complete() const { return !video.isEmpty() && !password.empty() && !fingerprint.empty(); }
};
Described readDescription(const QByteArray& text);

struct Announced {
    Mode mode;
    Codec codec;
    int kbps = 0;
    int audioChannels = 2;
    Bytes key;
    std::uint32_t keyId = 0;
    std::string user, password, fingerprint, localAddress;
    int bundlePort = 0, videoPort = 0;
};
QByteArray announcement(const Announced& a);

// The rig's name for its second service is the first one's, counted up by one.
std::string countUp(std::string hex);
std::string countDown(std::string hex);
// 12 bytes of salt made of the key's number.
Bytes saltOf(std::uint32_t keyId);

} // namespace kumori::nvst
