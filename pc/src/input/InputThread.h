#pragma once

#include "input/InputCore.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace kumori {

// The thread the mouse and keyboard are read on: sleeps until the windowing system has something,
// on posted work and on the next time movement is due.
class InputThread {
public:
    InputThread();
    ~InputThread();
    InputThread(const InputThread&) = delete;
    InputThread& operator=(const InputThread&) = delete;

    void start(std::function<void()> body);
    // Asks the body to return and waits for it.
    void stop();
    bool stopping() const { return m_stopping.load(std::memory_order_relaxed); }

    void post(std::function<void()> work);
    // Posts and waits until it has run. Runs it here if the thread is not up.
    void call(std::function<void()> work);
    void runPosted();

    using Deadline = std::optional<InputCore::Clock::time_point>;
#ifdef _WIN32
    // Waits for a message to this thread, for posted work, or until `deadline`.
    void wait(Deadline deadline);
#else
    // Waits for `fd` to be readable, for posted work, or until `deadline`. True when `fd` is.
    bool wait(int fd, Deadline deadline);
#endif

private:
    void wake();

    std::thread m_thread;
    std::atomic<bool> m_stopping{false};
#ifdef _WIN32
    void* m_wake = nullptr;
    void* m_timer = nullptr;
#else
    int m_wake = -1;
#endif
    std::mutex m_lock;
    std::vector<std::function<void()>> m_posted;
};

} // namespace kumori
