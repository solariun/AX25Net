// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/core/Net.cpp
//  Layer:  Core (TCP)
//
//  What this file does
//  -------------------
//  Net.h.  Names resolve with getaddrinfo (IPv4); sockets are
//  non-blocking and close-on-exec; SIGPIPE is avoided with MSG_NOSIGNAL
//  (Linux) or SO_NOSIGPIPE (macOS).
// ============================================================================
#include "Net.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

namespace axn {

namespace {

#ifdef MSG_NOSIGNAL
const int kSendFlags = MSG_NOSIGNAL;
#else
const int kSendFlags = 0;
#endif

bool resolve(const std::string& host, int port, struct sockaddr_in& sa, std::string& error) {
    std::memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(static_cast<unsigned short>(port));
    const std::string h = host.empty() || host == "*" ? "0.0.0.0" : host == "localhost" ? "127.0.0.1" : host;
    if (::inet_pton(AF_INET, h.c_str(), &sa.sin_addr) == 1) return true;
    struct addrinfo hints, *res = 0;
    std::memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (::getaddrinfo(h.c_str(), 0, &hints, &res) != 0 || !res) {
        error = "cannot resolve " + h;
        return false;
    }
    sa.sin_addr = reinterpret_cast<struct sockaddr_in*>(res->ai_addr)->sin_addr;
    ::freeaddrinfo(res);
    return true;
}

void prepare(int fd) {
    setNonBlocking(fd);
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
    int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
}

}  // namespace

void setNonBlocking(int fd) { ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }

int tcpListen(const std::string& host, int port, std::string& error) {
    struct sockaddr_in sa;
    if (!resolve(host, port, sa, error)) return -1;
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        error = std::string("socket: ") + std::strerror(errno);
        return -1;
    }
    int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    prepare(fd);
    if (::bind(fd, reinterpret_cast<struct sockaddr*>(&sa), sizeof sa) != 0 || ::listen(fd, 16) != 0) {
        error = "listen " + host + ":" + std::to_string(port) + ": " + std::strerror(errno);
        ::close(fd);
        return -1;
    }
    return fd;
}

int tcpConnect(const std::string& host, int port, bool* inProgress, std::string& error) {
    struct sockaddr_in sa;
    if (inProgress) *inProgress = false;
    if (!resolve(host, port, sa, error)) return -1;
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        error = std::string("socket: ") + std::strerror(errno);
        return -1;
    }
    prepare(fd);
    int one = 1;
    ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&sa), sizeof sa) != 0) {
        if (errno == EINPROGRESS) {
            if (inProgress) *inProgress = true;
            return fd;
        }
        error = "connect " + host + ":" + std::to_string(port) + ": " + std::strerror(errno);
        ::close(fd);
        return -1;
    }
    return fd;
}

int boundPort(int fd) {
    struct sockaddr_in sa;
    socklen_t len = sizeof sa;
    if (::getsockname(fd, reinterpret_cast<struct sockaddr*>(&sa), &len) != 0) return -1;
    return ntohs(sa.sin_port);
}

std::string peerName(int fd) {
    struct sockaddr_in sa;
    socklen_t len = sizeof sa;
    if (::getpeername(fd, reinterpret_cast<struct sockaddr*>(&sa), &len) != 0) return "?";
    char b[64];
    ::inet_ntop(AF_INET, &sa.sin_addr, b, sizeof b);
    return std::string(b) + ":" + std::to_string(ntohs(sa.sin_port));
}

// ---- Listener

Listener::Listener(Loop& loop) : loop_(loop), fd_(-1), watch_(0) {}
Listener::~Listener() { close(); }

bool Listener::listen(const std::string& host, int port, std::string& error) {
    close();
    fd_ = tcpListen(host, port, error);
    if (fd_ < 0) return false;
    host_ = host;
    watch_ = loop_.watch(fd_, POLLIN, [this](short) {
        for (;;) {
            int c = ::accept(fd_, 0, 0);
            if (c < 0) return;
            prepare(c);
            int one = 1;
            ::setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
            if (onAccept) onAccept(c);
            else ::close(c);
            if (fd_ < 0) return;  // closed by the callback
        }
    });
    return true;
}

void Listener::close() {
    if (watch_) loop_.unwatch(watch_);
    watch_ = 0;
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
}

int Listener::port() const { return fd_ >= 0 ? boundPort(fd_) : -1; }
std::string Listener::address() const { return host_ + ":" + std::to_string(port()); }

// ---- Socket

Socket::Socket(Loop& loop, int fd, bool connecting)
    : loop_(loop), fd_(fd), watch_(0), timer_(0), connecting_(connecting), closing_(false), paused_(false), in_(0), outCount_(0),
      alive_(new bool(true)) {
    peer_ = connecting ? std::string() : peerName(fd);
    watch_ = loop_.watch(fd_, connecting ? POLLOUT : POLLIN, [this](short ev) { onIo(ev); });
}

Socket::~Socket() {
    *alive_ = false;
    if (watch_) loop_.unwatch(watch_);
    if (timer_) loop_.cancel(timer_);
    if (fd_ >= 0) ::close(fd_);
}

void Socket::update() {
    if (fd_ < 0) return;
    short ev = 0;
    if (connecting_) ev = POLLOUT;
    else {
        if (!paused_ && !closing_) ev |= POLLIN;
        if (!out_.empty()) ev |= POLLOUT;
        if (closing_ && out_.empty()) {
            finish("closed");
            return;
        }
    }
    loop_.setEvents(watch_, ev);
}

void Socket::finish(const std::string& why) {
    if (fd_ < 0) return;
    loop_.unwatch(watch_);
    watch_ = 0;
    if (timer_) loop_.cancel(timer_);
    timer_ = 0;
    ::close(fd_);
    fd_ = -1;
    if (onClose) {
        std::function<void(const std::string&)> f = onClose;
        f(why);  // (may delete this)
    }
}

bool Socket::send(const void* data, std::size_t n) {
    if (fd_ < 0 || closing_) return false;
    if (n == 0) return true;
    out_.append(static_cast<const char*>(data), n);
    if (!connecting_) {
        // try at once
        ssize_t w = ::send(fd_, out_.data(), out_.size(), kSendFlags);
        if (w > 0) {
            outCount_ += static_cast<std::uint64_t>(w);
            out_.erase(0, static_cast<std::size_t>(w));
        }
    }
    update();
    return true;
}

void Socket::pauseReading(bool p) {
    if (paused_ == p) return;
    paused_ = p;
    update();
}

void Socket::close(bool flush) {
    if (fd_ < 0) return;
    if (!flush || out_.empty() || connecting_) {
        out_.clear();
        finish("closed");
        return;
    }
    closing_ = true;
    std::shared_ptr<bool> alive = alive_;
    timer_ = loop_.after(5000, [this, alive]() {
        if (!*alive) return;
        timer_ = 0;
        out_.clear();
        finish("closed (flush timeout)");
    });
    update();
}

void Socket::onIo(short ev) {
    std::shared_ptr<bool> alive = alive_;
    if (connecting_) {
        int err = 0;
        socklen_t len = sizeof err;
        ::getsockopt(fd_, SOL_SOCKET, SO_ERROR, &err, &len);
        if (err != 0 || (ev & (POLLERR | POLLNVAL))) {
            finish(std::string("connect failed: ") + std::strerror(err ? err : ECONNREFUSED));
            return;
        }
        connecting_ = false;
        peer_ = peerName(fd_);
        if (onConnect) onConnect();
        if (!*alive) return;
        update();
        if (!out_.empty()) ev = POLLOUT;
        else return;
    }
    if (ev & POLLOUT) {
        while (!out_.empty()) {
            ssize_t w = ::send(fd_, out_.data(), out_.size(), kSendFlags);
            if (w > 0) {
                outCount_ += static_cast<std::uint64_t>(w);
                out_.erase(0, static_cast<std::size_t>(w));
                continue;
            }
            if (w < 0 && errno == EINTR) continue;
            if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
            finish(std::string("write: ") + std::strerror(errno));
            return;
        }
        update();
        if (!*alive || fd_ < 0) return;
    }
    if (ev & (POLLIN | POLLHUP | POLLERR)) {
        char buf[8192];
        for (int round = 0; round < 8; ++round) {
            if ((paused_ && !(ev & POLLHUP)) || closing_) break;  // (a hang-up is read anyway: no busy loop)
            ssize_t r = ::recv(fd_, buf, sizeof buf, 0);
            if (r > 0) {
                in_ += static_cast<std::uint64_t>(r);
                if (onData) onData(buf, static_cast<std::size_t>(r));
                if (!*alive || fd_ < 0) return;
                if (static_cast<std::size_t>(r) < sizeof buf) break;
                continue;
            }
            if (r == 0) {
                finish("closed by peer");
                return;
            }
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            finish(std::string("read: ") + std::strerror(errno));
            return;
        }
    }
}

}  // namespace axn
