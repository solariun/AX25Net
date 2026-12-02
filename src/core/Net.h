// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/core/Net.h
//  Layer:  Core (TCP)
//
//  What this file does
//  -------------------
//  TCP on the Loop, non-blocking throughout:
//    - tcpListen / tcpConnect: sockets (IPv4 names and dotted addresses;
//      port 0 picks a free port, boundPort() tells which);
//    - Listener: accepts and hands out each new descriptor;
//    - Socket: one connected stream with an output buffer (send() never
//      blocks; pending() is what waits), read pausing for back-pressure,
//      close after the buffer is written, and callbacks for data, connect
//      and close.  A Socket may be deleted from inside its own callbacks.
// ============================================================================
#ifndef AXN_CORE_NET_H
#define AXN_CORE_NET_H

#include <functional>
#include <memory>
#include <string>

#include "Loop.h"

namespace axn {

int tcpListen(const std::string& host, int port, std::string& error);
// Starts a connect; *inProgress true if it completes later (POLLOUT).
int tcpConnect(const std::string& host, int port, bool* inProgress, std::string& error);
int boundPort(int fd);
std::string peerName(int fd);
void setNonBlocking(int fd);

class Listener {
public:
    explicit Listener(Loop& loop);
    ~Listener();
    bool listen(const std::string& host, int port, std::string& error);
    void close();
    bool open() const { return fd_ >= 0; }
    int port() const;
    std::string address() const;  // "host:port"
    std::function<void(int fd)> onAccept;

private:
    Loop& loop_;
    int fd_, watch_;
    std::string host_;
};

class Socket {
public:
    // Takes a connected (or connecting, if `connecting`) descriptor.
    Socket(Loop& loop, int fd, bool connecting = false);
    ~Socket();

    std::function<void()> onConnect;                   // a connecting socket is up
    std::function<void(const char*, std::size_t)> onData;
    std::function<void(const std::string& why)> onClose;  // once; the fd is closed

    bool send(const void* data, std::size_t n);
    bool send(const std::string& s) { return send(s.data(), s.size()); }
    std::size_t pending() const { return out_.size(); }
    void pauseReading(bool paused);
    bool paused() const { return paused_; }
    // Closes now (`flush`: after what is pending is written, 5 s at most).
    void close(bool flush = true);
    bool open() const { return fd_ >= 0 && !closing_; }
    bool connected() const { return fd_ >= 0 && !connecting_; }
    const std::string& peer() const { return peer_; }
    std::uint64_t bytesIn() const { return in_; }
    std::uint64_t bytesOut() const { return outCount_; }

private:
    Socket(const Socket&);
    Socket& operator=(const Socket&);
    void onIo(short revents);
    void update();
    void finish(const std::string& why);

    Loop& loop_;
    int fd_, watch_, timer_;
    bool connecting_, closing_, paused_;
    std::string out_, peer_;
    std::uint64_t in_, outCount_;
    std::shared_ptr<bool> alive_;
};

}  // namespace axn

#endif
