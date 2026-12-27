#pragma once

#include <QThreadPool>

namespace kumori {

// A slow terminal must not hold up input, incoming packets or the pool that stops a stream.
inline QThreadPool& reports()
{
    struct Pool : QThreadPool {
        Pool()
        {
            setMaxThreadCount(1);
            setExpiryTimeout(-1);
        }
    };
    static Pool pool;
    return pool;
}

} // namespace kumori
