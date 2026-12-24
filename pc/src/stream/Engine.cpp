#include "stream/Engine.h"

#include "stream/webrtc/WebRtcEngine.h"

namespace kumori {

StreamEngine* StreamEngine::make(const EngineConfig& c, QObject* parent)
{
    return new WebRtcEngine(c, parent);
}

} // namespace kumori
