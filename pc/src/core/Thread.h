#pragma once

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <pthread.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

#include <string>

namespace kumori {

#ifdef __linux__
// Asks the desktop to do it, where the user may not. Set once, before the first of these threads.
inline void (*askToHurry)(int process, int thread, int nice) = nullptr;
#endif

// Has the calling thread go ahead of ordinary work, so that one busy program cannot crowd it out.
inline void hurryThread()
{
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#elif defined(__linux__)
    constexpr int Nice = -10;
    if (setpriority(PRIO_PROCESS, 0, Nice) != 0 && askToHurry) askToHurry(getpid(), gettid(), Nice); // 0 is this thread alone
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
