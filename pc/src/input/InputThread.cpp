#include "input/InputThread.h"

#include "core/Thread.h"

#include <semaphore>

#ifdef _WIN32
#include <windows.h>
#else
#include <poll.h>
#include <pthread.h>
#include <sys/eventfd.h>
#include <unistd.h>
#endif

namespace kumori {

#ifdef _WIN32

InputThread::InputThread()
    : m_wake(CreateEventW(nullptr, FALSE, FALSE, nullptr)),
      m_timer(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS))
{
    // Windows before version 1803 only has the coarse kind.
    if (!m_timer)
        m_timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
}

InputThread::~InputThread()
{
    stop();
    CloseHandle(m_timer);
    CloseHandle(m_wake);
}

void InputThread::wake() { SetEvent(m_wake); }

void InputThread::wait(Deadline deadline)
{
    const HANDLE handles[] = {m_wake, m_timer};
    if (deadline) {
        const auto left = std::chrono::duration_cast<std::chrono::nanoseconds>(*deadline - InputCore::Clock::now());
        LARGE_INTEGER due; // in steps of 100 ns, negative for a time from now
        due.QuadPart = -std::max<LONGLONG>(left.count() / 100, 1);
        SetWaitableTimer(m_timer, &due, 0, nullptr, nullptr, FALSE);
    }
    MsgWaitForMultipleObjects(deadline ? 2 : 1, handles, FALSE, INFINITE, QS_ALLINPUT);
}

#else

InputThread::InputThread() : m_wake(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)) {}

InputThread::~InputThread()
{
    stop();
    close(m_wake);
}

void InputThread::wake()
{
    const std::uint64_t one = 1;
    [[maybe_unused]] const auto written = write(m_wake, &one, sizeof one);
}

bool InputThread::wait(int fd, Deadline deadline)
{
    pollfd fds[] = {{fd, POLLIN, 0}, {m_wake, POLLIN, 0}};
    timespec left{};
    if (deadline) {
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(*deadline - InputCore::Clock::now()).count();
        if (ns > 0)
            left = {time_t(ns / 1'000'000'000), long(ns % 1'000'000'000)};
    }
    if (ppoll(fds, 2, deadline ? &left : nullptr, nullptr) < 0)
        return false;
    if (fds[1].revents) {
        std::uint64_t count;
        [[maybe_unused]] const auto got = read(m_wake, &count, sizeof count);
    }
    return fds[0].revents != 0;
}

#endif

void InputThread::start(std::function<void()> body)
{
    m_stopping = false;
    m_thread = std::thread([body = std::move(body)] {
#ifdef _WIN32
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
#else
        pthread_setname_np(pthread_self(), "kumori-input");
        hurryThread();
#endif
        body();
    });
}

void InputThread::stop()
{
    if (!m_thread.joinable())
        return;
    m_stopping = true;
    post([] {});
    m_thread.join();
    runPosted();
}

void InputThread::post(std::function<void()> work)
{
    {
        const std::lock_guard hold(m_lock);
        m_posted.push_back(std::move(work));
    }
    wake();
}

void InputThread::call(std::function<void()> work)
{
    if (!m_thread.joinable() || std::this_thread::get_id() == m_thread.get_id()) {
        work();
        return;
    }
    std::binary_semaphore done(0);
    post([&] {
        work();
        done.release();
    });
    done.acquire();
}

void InputThread::runPosted()
{
    std::vector<std::function<void()>> work;
    {
        const std::lock_guard hold(m_lock);
        work.swap(m_posted);
    }
    for (auto& w : work)
        w();
}

} // namespace kumori
