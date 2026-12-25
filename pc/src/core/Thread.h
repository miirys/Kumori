#pragma once

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <pthread.h>
#endif

#include <string>

namespace kumori {

// Gives the calling thread a name for debuggers and profilers. These threads carry the stream, so
// on Windows, where one busy program can crowd out another, they also go ahead of ordinary work.
inline void nameStreamThread(const char* name)
{
#ifdef _WIN32
    const std::string narrow(name);
    SetThreadDescription(GetCurrentThread(), std::wstring(narrow.begin(), narrow.end()).c_str());
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#elif defined(__linux__)
    pthread_setname_np(pthread_self(), name);
#endif
}

} // namespace kumori
