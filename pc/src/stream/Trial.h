#pragma once

#include <QByteArray>
#include <QList>

namespace kumori {

// For comparing in a real game: KUMORI_WITHOUT=reports,encoder leaves those changes out of a run.
// It goes again before a release.
inline bool trial(const char* name)
{
    static const auto without = qgetenv("KUMORI_WITHOUT").split(',');
    return !without.contains(name);
}

} // namespace kumori
