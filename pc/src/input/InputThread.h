#pragma once

#include "input/InputCore.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace kumori {

// The thread the mouse and keyboard are read on: sleeps on the windowing system's socket, on posted
// work and on the next time movement is due.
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

    // Waits for `fd` to be readable, for posted work, or until `deadline`. True when `fd` is.
    bool wait(int fd, std::optional<InputCore::Clock::time_point> deadline);

private:
    std::thread m_thread;
    std::atomic<bool> m_stopping{false};
    int m_wake = -1;
    std::mutex m_lock;
    std::vector<std::function<void()>> m_posted;
};

} // namespace kumori
