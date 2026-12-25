#include "stream/Engine.h"

#include "stream/nvst/NvstEngine.h"
#include "stream/webrtc/WebRtcEngine.h"

namespace kumori {

StreamEngine* StreamEngine::make(const EngineConfig& c, QObject* parent)
{
    if (c.session.transport == Transport::Nvst) return new NvstEngine(c, parent);
    return new WebRtcEngine(c, parent);
}

} // namespace kumori
