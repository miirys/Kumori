#include "input/InputThread.h"

#include <poll.h>
#include <pthread.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <semaphore>

namespace kumori {

InputThread::InputThread() : m_wake(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)) {}

InputThread::~InputThread()
{
    stop();
    close(m_wake);
}

void InputThread::start(std::function<void()> body)
{
    m_stopping = false;
    m_thread = std::thread([body = std::move(body)] {
        pthread_setname_np(pthread_self(), "kumori-input");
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
    const std::uint64_t one = 1;
    [[maybe_unused]] const auto written = write(m_wake, &one, sizeof one);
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

bool InputThread::wait(int fd, std::optional<InputCore::Clock::time_point> deadline)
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

} // namespace kumori
