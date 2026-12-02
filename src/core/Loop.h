// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/core/Loop.h
//  Layer:  Core (event loop)
//
//  What this file does
//  -------------------
//  The one event loop the whole stack runs on (no threads inside the
//  stack): file descriptors watched with poll(2), timers in milliseconds
//  of the monotonic clock, and post() to run a function on the loop from
//  another thread (the TUI).  Callbacks may add or remove watches and
//  timers, their own included.
//
//  The loop's mutex is held while callbacks run and released while poll()
//  waits, so another thread (the TUI) can lock it and read or change the
//  stack between rounds:   std::lock_guard<std::recursive_mutex> g(loop.mutex());
// ============================================================================
#ifndef AXN_CORE_LOOP_H
#define AXN_CORE_LOOP_H

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <vector>

namespace axn {

typedef std::uint64_t Ms;
Ms nowMs();  // monotonic milliseconds

class Loop {
public:
    typedef std::function<void(short revents)> IoFn;

    Loop();
    ~Loop();

    // Watches fd for `events` (POLLIN, POLLOUT); returns a watch id.
    int watch(int fd, short events, IoFn fn);
    void setEvents(int id, short events);
    void unwatch(int id);

    int every(int ms, std::function<void()> fn);  // a timer id
    int after(int ms, std::function<void()> fn);
    void cancel(int timerId);

    // Runs fn on the loop's thread at the start of the next round (safe
    // from any thread; wakes a waiting poll).
    void post(std::function<void()> fn);

    // One round: wait at most maxWaitMs for I/O or the next timer, then run
    // what is due.
    void runOnce(int maxWaitMs);
    // Rounds until stop() (from a callback or another thread).
    void run();
    void stop();
    bool stopped() const { return stop_; }
    // Rounds for `ms` milliseconds (tests).
    void runFor(int ms);
    // Rounds until cond() is true or `ms` pass; returns cond().
    bool runUntil(std::function<bool()> cond, int ms);

    std::recursive_mutex& mutex() { return mutex_; }

private:
    struct Watch {
        int fd;
        short events;
        IoFn fn;
    };
    struct Timer {
        Ms due;
        int period;  // 0 = once
        std::function<void()> fn;
    };
    Loop(const Loop&);
    Loop& operator=(const Loop&);

    std::recursive_mutex mutex_;
    std::map<int, Watch> watches_;
    std::map<int, Timer> timers_;
    int nextId_;
    volatile bool stop_;
    int wake_[2];
    std::mutex postMutex_;
    std::vector<std::function<void()> > posted_;
};

}  // namespace axn

#endif
