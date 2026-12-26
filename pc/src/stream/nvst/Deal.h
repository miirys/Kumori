#pragma once

#include "stream/media/AudioOut.h"
#include "stream/nvst/Udp.h"

#include <optional>

namespace kumori {

// What the handshake settled: where the rig listens, how each side proves itself, and the key the
// pictures are locked with. None of it may reach a log.
struct NvstDeal {
    std::vector<Peer> peers; // the first is where everything goes; the rest are only opened
    bool shared = false;     // the pictures come in on the bundle's socket
    Bytes videoKey;          // 32 bytes of key and 12 of salt
    int videoTag = 8;
    bool cursorChannel = false, feedbackChannel = true;
    bool pointerChanged = false; // an earlier stream of this session left the rig's pointer settings changed
    std::string localUser, localPassword;
    std::string videoUser, bundleUser, remotePassword; // the rig's names for its two services
    std::string remoteFingerprint;
    std::optional<AudioLayout> audio; // unset when the rig has yet to say what it sends
};

} // namespace kumori
