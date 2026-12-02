// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/core/Loop.cpp
//  Layer:  Core (event loop)
//
//  What this file does
//  -------------------
//  Loop.h: poll(2) over the watched descriptors and a self-pipe (post and
//  stop wake it), timers in a map by id.
// ============================================================================
#include "Loop.h"

#include <fcntl.h>
#include <poll.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>

namespace axn {

Ms nowMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<Ms>(ts.tv_sec) * 1000u + static_cast<Ms>(ts.tv_nsec) / 1000000u;
}

Loop::Loop() : nextId_(1), stop_(false) {
    wake_[0] = wake_[1] = -1;
    if (::pipe(wake_) == 0) {
        for (int i = 0; i < 2; ++i) {
            ::fcntl(wake_[i], F_SETFL, ::fcntl(wake_[i], F_GETFL, 0) | O_NONBLOCK);
            ::fcntl(wake_[i], F_SETFD, FD_CLOEXEC);
        }
    }
}

Loop::~Loop() {
    if (wake_[0] >= 0) ::close(wake_[0]);
    if (wake_[1] >= 0) ::close(wake_[1]);
}

int Loop::watch(int fd, short events, IoFn fn) {
    std::lock_guard<std::recursive_mutex> g(mutex_);
    Watch w = {fd, events, fn};
    watches_[nextId_] = w;
    return nextId_++;
}

void Loop::setEvents(int id, short events) {
    std::lock_guard<std::recursive_mutex> g(mutex_);
    std::map<int, Watch>::iterator i = watches_.find(id);
    if (i != watches_.end()) i->second.events = events;
}

void Loop::unwatch(int id) {
    std::lock_guard<std::recursive_mutex> g(mutex_);
    watches_.erase(id);
}

int Loop::every(int ms, std::function<void()> fn) {
    std::lock_guard<std::recursive_mutex> g(mutex_);
    Timer t = {nowMs() + static_cast<Ms>(ms), ms > 0 ? ms : 1, fn};
    timers_[nextId_] = t;
    return nextId_++;
}

int Loop::after(int ms, std::function<void()> fn) {
    std::lock_guard<std::recursive_mutex> g(mutex_);
    Timer t = {nowMs() + static_cast<Ms>(ms < 0 ? 0 : ms), 0, fn};
    timers_[nextId_] = t;
    return nextId_++;
}

void Loop::cancel(int id) {
    std::lock_guard<std::recursive_mutex> g(mutex_);
    timers_.erase(id);
}

void Loop::post(std::function<void()> fn) {
    {
        std::lock_guard<std::mutex> g(postMutex_);
        posted_.push_back(fn);
    }
    if (wake_[1] >= 0) {
        const char c = 1;
        ssize_t r = ::write(wake_[1], &c, 1);
        (void)r;
    }
}

void Loop::stop() {
    stop_ = true;
    if (wake_[1] >= 0) {
        const char c = 0;
        ssize_t r = ::write(wake_[1], &c, 1);
        (void)r;
    }
}

void Loop::runOnce(int maxWaitMs) {
    std::vector<struct pollfd> fds;
    std::vector<int> ids;
    int wait = maxWaitMs;
    {
        std::lock_guard<std::recursive_mutex> g(mutex_);
        const Ms now = nowMs();
        for (std::map<int, Timer>::const_iterator t = timers_.begin(); t != timers_.end(); ++t) {
            const long left = t->second.due > now ? static_cast<long>(t->second.due - now) : 0;
            if (left < wait) wait = static_cast<int>(left);
        }
        {
            std::lock_guard<std::mutex> pg(postMutex_);
            if (!posted_.empty()) wait = 0;
        }
        struct pollfd w = {wake_[0], POLLIN, 0};
        fds.push_back(w);
        ids.push_back(0);
        for (std::map<int, Watch>::const_iterator i = watches_.begin(); i != watches_.end(); ++i) {
            struct pollfd p = {i->second.fd, i->second.events, 0};
            fds.push_back(p);
            ids.push_back(i->first);
        }
    }
    int n = ::poll(&fds[0], static_cast<nfds_t>(fds.size()), wait < 0 ? 0 : wait);
    if (n < 0 && errno != EINTR) n = 0;

    std::lock_guard<std::recursive_mutex> g(mutex_);
    if (fds[0].revents & POLLIN) {
        char buf[64];
        while (::read(wake_[0], buf, sizeof buf) > 0) {
        }
    }
    std::vector<std::function<void()> > posted;
    {
        std::lock_guard<std::mutex> pg(postMutex_);
        posted.swap(posted_);
    }
    for (std::size_t i = 0; i < posted.size(); ++i) posted[i]();

    for (std::size_t k = 1; k < fds.size() && n > 0; ++k) {
        if (!fds[k].revents) continue;
        std::map<int, Watch>::iterator i = watches_.find(ids[k]);
        if (i == watches_.end() || i->second.fd != fds[k].fd) continue;  // removed meanwhile
        IoFn fn = i->second.fn;  // (a copy: the callback may unwatch itself)
        fn(fds[k].revents);
    }

    const Ms now = nowMs();
    std::vector<int> due;
    for (std::map<int, Timer>::const_iterator t = timers_.begin(); t != timers_.end(); ++t)
        if (t->second.due <= now) due.push_back(t->first);
    for (std::size_t k = 0; k < due.size(); ++k) {
        std::map<int, Timer>::iterator t = timers_.find(due[k]);
        if (t == timers_.end()) continue;
        std::function<void()> fn = t->second.fn;
        if (t->second.period > 0) t->second.due = now + static_cast<Ms>(t->second.period);
        else timers_.erase(t);
        fn();
    }
}

void Loop::run() {
    stop_ = false;
    while (!stop_) runOnce(100);
}

void Loop::runFor(int ms) {
    const Ms end = nowMs() + static_cast<Ms>(ms);
    while (nowMs() < end) runOnce(static_cast<int>(end - nowMs()) > 10 ? 10 : static_cast<int>(end - nowMs()));
}

bool Loop::runUntil(std::function<bool()> cond, int ms) {
    const Ms end = nowMs() + static_cast<Ms>(ms);
    while (!cond()) {
        if (nowMs() >= end) return cond();
        runOnce(5);
    }
    return true;
}

}  // namespace axn
