#pragma once

#include "gfn/Models.h"
#include "gfn/Playtime.h"

// A made-up catalogue for screenshots and tests. No network, no account, no real artwork.
namespace kumori::fixtures {

QList<Game> games();
QList<Shelf> shelves();
QList<PlayedSession> sessions();

} // namespace kumori::fixtures
