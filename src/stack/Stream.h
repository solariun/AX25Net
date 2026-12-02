// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/stack/Stream.h
//  Layer:  Stack (sessions)
//
//  What this file does
//  -------------------
//  Stream: one reliable, ordered byte stream to another station, whatever
//  carries it: an AX.25 connected session (KISS transports), a VARA
//  connection, or a channel multiplexed on a peer link.  Services (the
//  host API, the gateway, IRC, the node prompt) only see Streams.
//
//  Streams are shared_ptr: the stack keeps every one in its session list;
//  a service keeps the ones it serves.  Callbacks are set by whoever
//  serves the stream and may be replaced (the node prompt hands a stream
//  over to a service).  Data sent before the stream is connected waits.
// ============================================================================
#ifndef AXN_STACK_STREAM_H
#define AXN_STACK_STREAM_H

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace axn {

class Stream {
public:
    enum State { Connecting, Connected, Closing, Closed };

    Stream() : bytesIn(0), bytesOut(0), incoming(false), opened(0), closedAt(0) {}
    virtual ~Stream() {}

    std::function<void()> onConnect;
    std::function<void(const std::uint8_t* data, std::size_t n)> onData;
    std::function<void(const std::string& why)> onClose;  // once

    virtual bool send(const std::uint8_t* data, std::size_t n) = 0;
    bool send(const std::string& s) { return send(reinterpret_cast<const std::uint8_t*>(s.data()), s.size()); }
    // Bytes sent but not yet delivered (queued and unacknowledged).
    virtual std::size_t backlog() const = 0;
    // Graceful close (pending data first where the carrier allows).
    virtual void close() = 0;
    virtual State state() const = 0;
    bool connected() const { return state() == Connected; }
    bool closed() const { return state() == Closed; }

    // Who and how: "W1AW-7", "N0CALL-6", "radio", "ax25" | "vara" | "link".
    std::string remote, local, via, kind;
    std::string service;      // what serves it (shown in the session list)
    std::uint64_t bytesIn, bytesOut;
    bool incoming;
    std::uint64_t opened;     // nowMs() when made
    std::uint64_t closedAt;   // nowMs() when the stack saw it closed (0: open)
    std::string closeReason;

    static const char* stateName(State s) {
        switch (s) {
            case Connecting: return "connecting";
            case Connected: return "connected";
            case Closing: return "closing";
            default: return "closed";
        }
    }

protected:
    // For implementations: fire the callbacks (copies: a callback may replace them).
    void fireConnect() {
        std::function<void()> f = onConnect;
        if (f) f();
    }
    void fireData(const std::uint8_t* d, std::size_t n) {
        bytesIn += n;
        std::function<void(const std::uint8_t*, std::size_t)> f = onData;
        if (f) f(d, n);
    }
    void fireClose(const std::string& why) {
        closeReason = why;
        std::function<void(const std::string&)> f = onClose;
        onClose = std::function<void(const std::string&)>();
        onConnect = std::function<void()>();  // (callbacks often hold the stream: no cycles left)
        onData = std::function<void(const std::uint8_t*, std::size_t)>();
        if (f) f(why);
    }
};

typedef std::shared_ptr<Stream> StreamPtr;

}  // namespace axn

#endif
