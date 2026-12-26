#pragma once

#include "gfn/Launch.h"
#include "stream/media/Hardware.h"

#include <QHash>
#include <QSet>
#include <QString>

// The session descriptions a rig and the browser client trade. The offer needs a few repairs, and
// the answer travels with a second description holding NVIDIA's own stream settings.
namespace kumori::sdp {

struct Offer {
    QString text;           // repaired, and holding only the codec that was picked
    QString ufrag;
    int partialMs = 300;    // how long a pointer or pad report may be retried
    Codec codec = Codec::H264;
    int payload = -1, resend = -1; // the codec's payload type, and the one its resent packets use
    int audioPayload = -1;
    int feedbackExtension = -1;    // transport wide sequence numbers, where the rig counts them
    bool wantsBitrate = false;     // it listens to receiver bitrate estimates
};

// "80-250-97-40.cloud.example" and "80.250.97.40" both mean 80.250.97.40.
QString publicIp(const QString& host);
QSet<int> offeredCodecs(const QString& offer);
Offer prepare(const QString& offer, const QString& server, Codec codec);
QString value(const QString& sdp, const QString& prefix);
// Says how much can be taken in, and asks for stereo.
QString answer(const QString& sdp, int videoKbps);
QString companion(const Mode& m, int kbps, Codec codec, int partialMs, const QString& answer);
// The companion with what the rig insists on for how pictures are coded.
QString insisted(const QString& companion, const QString& overrides);

} // namespace kumori::sdp
