// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/services/Pipe.cpp
//  Layer:  Services (plumbing)
//
//  What this file does
//  -------------------
//  Pipe.h.  A 50 ms timer watches the stream's backlog while TCP reading is
//  paused (streams have no "drained" event).
// ============================================================================
#include "services/Pipe.h"

namespace axn {

Pipe::Pipe(Loop& loop, std::unique_ptr<Socket> socket, StreamPtr stream, std::size_t highWater, const std::string& failText)
    : loop_(loop), socket_(std::move(socket)), stream_(stream), high_(highWater), failText_(failText), timer_(0), done_(false), wasConnected_(false), alive_(new bool(true)) {
    std::shared_ptr<bool> alive = alive_;
    socket_->onData = [this](const char* d, std::size_t n) {
        stream_->send(reinterpret_cast<const std::uint8_t*>(d), n);
        check();
    };
    socket_->onClose = [this, alive](const std::string& why) {
        if (!*alive) return;
        if (!wasConnected_ && !failText_.empty() && streamWhy_.empty()) stream_->send(failText_);
        stream_->close();  // (after its data is delivered)
        finish(streamWhy_.empty() ? "local side " + why : streamWhy_);
    };
    stream_->onData = [this, alive](const std::uint8_t* d, std::size_t n) {
        if (*alive && socket_) socket_->send(d, n);
    };
    stream_->onClose = [this, alive](const std::string& why) {
        if (!*alive) return;
        // TCP closes once its buffer is written; its onClose finishes the pipe
        streamWhy_ = why.empty() ? "closed" : why;
        if (socket_->open()) socket_->close(true);
        else finish(streamWhy_);
    };
    wasConnected_ = socket_->connected();
    socket_->onConnect = [this, alive]() {
        if (*alive) wasConnected_ = true;
    };
    timer_ = loop_.every(50, [this, alive]() {
        if (*alive) check();
    });
    if (stream_->closed()) {
        streamWhy_ = stream_->closeReason.empty() ? "closed" : stream_->closeReason;
        socket_->close(true);
    }
}

Pipe::~Pipe() {
    *alive_ = false;
    if (timer_) loop_.cancel(timer_);
    if (stream_) {
        stream_->onData = std::function<void(const std::uint8_t*, std::size_t)>();
        stream_->onClose = std::function<void(const std::string&)>();
        stream_->close();
    }
}

void Pipe::check() {
    if (!socket_ || done_) return;
    socket_->pauseReading(stream_->backlog() > high_ || stream_->state() == Stream::Connecting);
}

void Pipe::finish(const std::string& why) {
    if (done_) return;
    done_ = true;
    if (timer_) loop_.cancel(timer_);
    timer_ = 0;
    std::function<void(const std::string&)> f = onDone;
    if (f) {
        std::shared_ptr<bool> alive = alive_;
        loop_.post([f, why, alive]() {
            if (*alive) f(why);
        });
    }
}

}  // namespace axn
