#pragma once

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <pthread.h>
#include <sys/resource.h>
#endif

#include <string>

namespace kumori {

// Has the calling thread go ahead of ordinary work, so that one busy program cannot crowd it out.
// Linux only does it where the user may, and otherwise nothing changes.
inline void hurryThread()
{
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#elif defined(__linux__)
    setpriority(PRIO_PROCESS, 0, -10); // 0 is this thread alone
#endif
}

// Gives the calling thread a name for debuggers and profilers. These threads carry the stream, so
// they go ahead as well.
inline void nameStreamThread(const char* name)
{
#ifdef _WIN32
    const std::string narrow(name);
    SetThreadDescription(GetCurrentThread(), std::wstring(narrow.begin(), narrow.end()).c_str());
#elif defined(__linux__)
    pthread_setname_np(pthread_self(), name);
#endif
    hurryThread();
}

} // namespace kumori
