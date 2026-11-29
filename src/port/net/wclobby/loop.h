/* A thread that runs posted tasks and timers one at a time: the single owner
 * of a room's or the public lobby's state, which every callback reaches
 * through it. */
#ifndef SDL_PORT_NET_WCLOBBY_LOOP_H
#define SDL_PORT_NET_WCLOBBY_LOOP_H

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <thread>

namespace wcl {

/* Milliseconds on a steady clock. */
double NowMs();

class Loop {
public:
    Loop();
    ~Loop();
    Loop(const Loop &) = delete;
    Loop &operator=(const Loop &) = delete;

    void Post(std::function<void()> task);
    /* Runs task after ms; the number cancels it. */
    uint64_t After(double ms, std::function<void()> task);
    void Cancel(uint64_t timer);
    /* Ends the thread once what is queued has run; later posts are dropped.
     * Not from inside the loop. */
    void Stop();
    bool Inside() const;

private:
    using Clock = std::chrono::steady_clock;
    struct Timer {
        uint64_t id;
        std::function<void()> task;
    };
    void Run();

    std::mutex mMutex;
    std::condition_variable mCv;
    std::deque<std::function<void()>> mTasks;
    std::multimap<Clock::time_point, Timer> mTimers;
    std::map<uint64_t, std::multimap<Clock::time_point, Timer>::iterator> mTimerIndex;
    uint64_t mNextTimer = 0;
    bool mStopping = false;
    std::thread mThread;
};

} // namespace wcl

#endif
