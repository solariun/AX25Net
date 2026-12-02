// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/services/Pipe.h
//  Layer:  Services (plumbing)
//
//  What this file does
//  -------------------
//  Pipe: joins a local TCP Socket and a Stream (an AX.25 session, a VARA
//  connection, a peer-link channel) both ways:
//    - bytes from TCP go to the stream; reading TCP pauses while the
//      stream's backlog is above `highWater` (so a fast application cannot
//      queue megabytes for a 1200-baud link) and resumes below it;
//    - bytes from the stream go to TCP;
//    - either side closing closes the other (the stream after its data is
//      delivered, TCP after its buffer is written); then onDone.
//  The Pipe owns the Socket; whoever made the pipe keeps it until onDone.
// ============================================================================
#ifndef AXN_SERVICES_PIPE_H
#define AXN_SERVICES_PIPE_H

#include <functional>
#include <memory>

#include "core/Net.h"
#include "stack/Stream.h"

namespace axn {

class Pipe {
public:
    // failText: sent to the stream if the TCP side never connects (a
    // gateway whose target is down).
    Pipe(Loop& loop, std::unique_ptr<Socket> socket, StreamPtr stream, std::size_t highWater = 2048, const std::string& failText = std::string());
    ~Pipe();
    std::function<void(const std::string& why)> onDone;  // once, both sides closed or closing
    Socket* socket() { return socket_.get(); }
    StreamPtr stream() { return stream_; }
    bool done() const { return done_; }

private:
    Pipe(const Pipe&);
    Pipe& operator=(const Pipe&);
    void check();
    void finish(const std::string& why);

    Loop& loop_;
    std::unique_ptr<Socket> socket_;
    StreamPtr stream_;
    std::size_t high_;
    std::string streamWhy_, failText_;
    int timer_;
    bool done_, wasConnected_;
    std::shared_ptr<bool> alive_;
};

}  // namespace axn

#endif
