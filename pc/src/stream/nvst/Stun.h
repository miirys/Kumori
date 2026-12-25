#pragma once

#include "stream/nvst/Udp.h"

// The few STUN messages (RFC 5389) that open the way to a rig and keep it open. The rig tells a
// player's two sockets apart by the user name in them.
namespace kumori::stun {

Bytes request(const std::string& user, const std::string& password);
// The answer to a request the rig sent us.
Bytes answer(View request, const Peer& from, const std::string& password);
bool isMessage(View datagram);
bool isRequest(View datagram);

} // namespace kumori::stun
