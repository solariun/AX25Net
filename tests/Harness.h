// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   tests/Harness.h
//  Layer:  Tests (shared helpers)
//
//  What this file does
//  -------------------
//  What every test uses: check() with PASS / FAIL lines and a summary
//  (no third-party test framework), a TCP client and an echo server on
//  the Loop, stations made from INI text, and free ports.
// ============================================================================
#ifndef AXN_TESTS_HARNESS_H
#define AXN_TESTS_HARNESS_H

#include <signal.h>
#include <unistd.h>

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "app/Config.h"
#include "app/Station.h"
#include "core/Log.h"
#include "core/Net.h"

namespace t {

inline int& checks() {
    static int n = 0;
    return n;
}
inline int& failures() {
    static int n = 0;
    return n;
}

inline bool check(bool ok, const std::string& name, const std::string& detail = std::string()) {
    ++checks();
    if (!ok) ++failures();
    std::printf("%s  %s%s%s\n", ok ? "PASS" : "FAIL", name.c_str(), detail.empty() ? "" : "  -- ", detail.c_str());
    std::fflush(stdout);
    return ok;
}

inline int summary(const char* name) {
    std::printf("%s: %d/%d checks passed\n", name, checks() - failures(), checks());
    return failures() ? 1 : 0;
}

inline void quiet() {
    ::signal(SIGPIPE, SIG_IGN);
    axn::log::setStderr(std::getenv("AXN_TEST_LOG") != 0);
    axn::log::setLevel(std::getenv("AXN_TEST_LOG") ? axn::log::Debug : axn::log::Info);
}

// A port nobody listens on now.
inline int freePort() {
    std::string e;
    int fd = axn::tcpListen("127.0.0.1", 0, e);
    int p = axn::boundPort(fd);
    ::close(fd);
    return p;
}

// A TCP client on the loop: what it receives piles up in `got`.
class Client {
public:
    Client(axn::Loop& loop, int port) : closed(false), loop_(loop) {
        std::string e;
        bool inProgress = false;
        int fd = axn::tcpConnect("127.0.0.1", port, &inProgress, e);
        sock_.reset(new axn::Socket(loop, fd, inProgress));
        sock_->onData = [this](const char* d, std::size_t n) { got.append(d, n); };
        sock_->onClose = [this](const std::string&) { closed = true; };
    }
    void send(const std::string& s) { sock_->send(s); }
    void line(const std::string& s) { sock_->send(s + "\r\n"); }
    bool waitFor(const std::string& s, int ms = 5000) {
        return loop_.runUntil([this, &s]() { return got.find(s) != std::string::npos; }, ms);
    }
    bool waitClosed(int ms = 5000) {
        return loop_.runUntil([this]() { return closed; }, ms);
    }
    // the text after the first `s` (and drops what came before it)
    void consume(const std::string& s) {
        std::size_t p = got.find(s);
        if (p != std::string::npos) got.erase(0, p + s.size());
    }
    void close() { sock_->close(true); }
    std::string got;
    bool closed;

private:
    axn::Loop& loop_;
    std::unique_ptr<axn::Socket> sock_;
};

// Echoes whatever each client sends, prefixed by `tag` once per connection.
class Echo {
public:
    Echo(axn::Loop& loop, const std::string& tag = std::string()) : accepted(0), loop_(loop), listener_(loop), tag_(tag) {
        std::string e;
        listener_.listen("127.0.0.1", 0, e);
        listener_.onAccept = [this](int fd) {
            ++accepted;
            std::shared_ptr<axn::Socket> s(new axn::Socket(loop_, fd));
            axn::Socket* raw = s.get();
            if (!tag_.empty()) raw->send(tag_);
            raw->onData = [raw](const char* d, std::size_t n) { raw->send(d, n); };
            raw->onClose = [this, raw](const std::string&) {
                for (std::size_t i = 0; i < socks_.size(); ++i)
                    if (socks_[i].get() == raw) {
                        std::shared_ptr<axn::Socket> keep = socks_[i];
                        socks_.erase(socks_.begin() + static_cast<long>(i));
                        loop_.post([keep]() {});
                        return;
                    }
            };
            socks_.push_back(s);
        };
    }
    int port() const { return listener_.port(); }
    int open() const { return static_cast<int>(socks_.size()); }
    int accepted;

private:
    axn::Loop& loop_;
    axn::Listener listener_;
    std::string tag_;
    std::vector<std::shared_ptr<axn::Socket> > socks_;
};

// A station from INI text (fails the test if it does not parse or start).
inline std::unique_ptr<axn::app::Station> station(axn::Loop& loop, const std::string& ini) {
    axn::app::Config c;
    std::string e;
    if (!c.parse(ini, e)) {
        check(false, "config parses", e);
        return std::unique_ptr<axn::app::Station>();
    }
    std::unique_ptr<axn::app::Station> s(new axn::app::Station(loop, c));
    if (!s->start(e)) {
        check(false, "station starts", e);
        return std::unique_ptr<axn::app::Station>();
    }
    return s;
}

// The base of a test station's INI: callsign, a kiss-mem transport, test ports.
inline std::string base(const std::string& call, const std::string& channel, int hostPort = 0, int ircPort = 0) {
    return "[station]\ncallsign = " + call + "\n[host]\nlisten = 127.0.0.1:" + std::to_string(hostPort) + "\n[irc]\nlisten = 127.0.0.1:" + std::to_string(ircPort) +
           "\n[transport.air]\ntype = kiss-mem\nchannel = " + channel + "\ntxdelay = 0\nt1 = 400\nt2 = 20\nn2 = 5\nlink_baud = 1000000\n";
}

}  // namespace t

#endif
