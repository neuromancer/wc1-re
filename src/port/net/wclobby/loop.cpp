#include "loop.h"

namespace wcl {

double NowMs()
{
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

Loop::Loop()
{
    mThread = std::thread([this] { Run(); });
}

Loop::~Loop()
{
    Stop();
    if (mThread.joinable())
        mThread.detach();
}

void Loop::Post(std::function<void()> task)
{
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mStopping)
            return;
        mTasks.push_back(std::move(task));
    }
    mCv.notify_one();
}

uint64_t Loop::After(double ms, std::function<void()> task)
{
    auto due = Clock::now() + std::chrono::microseconds(int64_t(ms > 0 ? ms * 1000.0 : 0));
    uint64_t id;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mStopping)
            return 0;
        id = ++mNextTimer;
        mTimerIndex[id] = mTimers.emplace(due, Timer{id, std::move(task)});
    }
    mCv.notify_one();
    return id;
}

void Loop::Cancel(uint64_t timer)
{
    std::lock_guard<std::mutex> lock(mMutex);
    auto it = mTimerIndex.find(timer);
    if (it == mTimerIndex.end())
        return;
    mTimers.erase(it->second);
    mTimerIndex.erase(it);
}

void Loop::Stop()
{
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mStopping = true;
    }
    mCv.notify_one();
    if (mThread.joinable() && mThread.get_id() != std::this_thread::get_id())
        mThread.join();
}

bool Loop::Inside() const
{
    return mThread.get_id() == std::this_thread::get_id();
}

void Loop::Run()
{
    std::unique_lock<std::mutex> lock(mMutex);
    for (;;) {
        if (!mTasks.empty()) {
            auto task = std::move(mTasks.front());
            mTasks.pop_front();
            lock.unlock();
            task();
            lock.lock();
            continue;
        }
        if (mStopping)
            break;
        if (!mTimers.empty() && mTimers.begin()->first <= Clock::now()) {
            auto first = mTimers.begin();
            auto task = std::move(first->second.task);
            mTimerIndex.erase(first->second.id);
            mTimers.erase(first);
            lock.unlock();
            task();
            lock.lock();
            continue;
        }
        if (mTimers.empty())
            mCv.wait(lock);
        else
            mCv.wait_until(lock, mTimers.begin()->first);
    }
    mTimers.clear();
    mTimerIndex.clear();
}

} // namespace wcl
