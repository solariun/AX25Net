// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   tests/test_vara.cpp
//  Layer:  Tests (VARA host interface)
//
//  What this file does
//  -------------------
//  Two stations, each on its own fake VARA modem (a small server speaking
//  VARA's TCP host protocol: command port and data port), the two modems
//  joined by a pretend channel:
//    - the transports come up and send MYCALL with every local address,
//      BW2300, the extra init commands and LISTEN ON;
//    - CONNECT through the host API: the modem's CONNECTED, the called
//      station's service (SSID from the CONNECTED line) answers, data both
//      ways, BUFFER read as the backlog;
//    - one connection at a time (a second CONNECT is refused);
//    - closing: DISCONNECT, both sides closed;
//    - nobody answering: DISCONNECTED, an ERR;
//    - the modem going away and coming back: down, then up again.
// ============================================================================
#include "Harness.h"

using namespace axn;

namespace {

class FakeVara {
public:
    explicit FakeVara(Loop& loop, int cmdPort = 0, int dataPort = 0) : other(0), listening(false), busyTo(0), loop_(loop), cmdL_(loop), dataL_(loop) {
        std::string e;
        cmdL_.listen("127.0.0.1", cmdPort, e);
        dataL_.listen("127.0.0.1", dataPort, e);
        cmdL_.onAccept = [this](int fd) {
            cmd_.reset(new Socket(loop_, fd));
            cmd_->onData = [this](const char* d, std::size_t n) {
                lines_.feed(d, n, [this](const std::string& l) {
                    if (!trim(l).empty()) command(trim(l));
                });
            };
        };
        dataL_.onAccept = [this](int fd) {
            data_.reset(new Socket(loop_, fd));
            data_->onData = [this](const char* d, std::size_t n) {
                if (!connected || !other || !other->data_) return;
                reply("BUFFER " + std::to_string(n));
                other->data_->send(d, n);
                reply("BUFFER 0");
            };
        };
    }
    int cmdPort() const { return cmdL_.port(); }
    int dataPort() const { return dataL_.port(); }
    void reply(const std::string& l) {
        if (cmd_) cmd_->send(l + "\r");
    }
    bool has(const std::string& call) const {
        std::vector<std::string> w = words(mycalls);
        for (std::size_t i = 0; i < w.size(); ++i)
            if (w[i] == call) return true;
        return false;
    }
    void command(const std::string& l) {
        log.push_back(l);
        std::vector<std::string> w = words(l);
        const std::string c = upper(w[0]);
        if (c == "MYCALL") {
            mycalls = l.substr(7);
            reply("OK");
        } else if (c == "LISTEN") {
            listening = w.size() > 1 && upper(w[1]) == "ON";
            reply("OK");
        } else if (c == "CONNECT" && w.size() >= 3) {
            reply("PENDING");
            if (other && other->listening && other->has(w[2])) {
                connected = other->connected = true;
                reply("CONNECTED " + w[1] + " " + w[2] + " 2300");
                other->reply("CONNECTED " + w[1] + " " + w[2] + " 2300");
            } else {
                loop_.after(200, [this]() { reply("DISCONNECTED"); });
            }
        } else if (c == "DISCONNECT" || c == "ABORT") {
            if (connected) {
                connected = false;
                reply("DISCONNECTED");
                if (other && other->connected) {
                    other->connected = false;
                    other->reply("DISCONNECTED");
                }
            }
        } else if (c == "BW2300" || c == "BW500" || c == "BW2750" || c == "COMPRESSION" || c == "CHAT") {
            reply("OK");
        } else {
            reply("WRONG");
        }
    }
    bool sent(const std::string& l) const {
        for (std::size_t i = 0; i < log.size(); ++i)
            if (log[i] == l) return true;
        return false;
    }
    std::string mycalls;
    std::vector<std::string> log;
    FakeVara* other;
    bool listening, connected = false;
    int busyTo;

private:
    Loop& loop_;
    Listener cmdL_, dataL_;
    std::unique_ptr<Socket> cmd_, data_;
    LineSplitter lines_;
};

std::string vara(const std::string& call, const FakeVara& m) {
    return "[station]\ncallsign = " + call + "\n[host]\nlisten = 127.0.0.1:0\n[irc]\nlisten =\n[transport.hf]\ntype = vara\nport = " + std::to_string(m.cmdPort()) +
           "\ndata_port = " + std::to_string(m.dataPort()) + "\nretry = 1\nconnect_timeout = 10\nvara_init = COMPRESSION OFF; CHAT OFF\n";
}

}  // namespace

int main() {
    t::quiet();
    Loop loop;
    t::Echo echo(loop, "ECHO>");
    std::unique_ptr<FakeVara> ma(new FakeVara(loop)), mb(new FakeVara(loop));
    ma->other = mb.get();
    mb->other = ma.get();
    const int aCmd = ma->cmdPort(), aData = ma->dataPort();
    std::unique_ptr<app::Station> a = t::station(loop, vara("W1AW", *ma));
    std::unique_ptr<app::Station> b = t::station(loop, vara("N0CALL", *mb) + "[service.echo]\nssid = 7\ntarget = 127.0.0.1:" + std::to_string(echo.port()) + "\n");
    if (!a || !b) return t::summary("test_vara");
    Transport* ta = a->stack().transports()[0];
    t::check(loop.runUntil([&]() { return ta->up() && b->stack().transports()[0]->up() && mb->listening; }, 5000), "both VARA transports up, listening");
    t::check(mb->has("N0CALL") && mb->has("N0CALL-7") && mb->has("N0CALL-6"), "MYCALL lists every local address", mb->mycalls);
    t::check(mb->sent("BW2300") && mb->sent("COMPRESSION OFF") && mb->sent("CHAT OFF") && mb->sent("LISTEN ON"), "BW, the init commands, LISTEN ON");

    {
        t::Client c(loop, a->host()->port());
        c.waitFor("ready");
        c.line("CONNECT N0CALL-7");
        t::check(c.waitFor("OK CONNECTED N0CALL-7 hf"), "CONNECT through VARA");
        t::check(ma->sent("CONNECT W1AW N0CALL-7"), "the modem was told CONNECT W1AW N0CALL-7");
        t::check(c.waitFor("ECHO>"), "the called station's service (by the SSID in CONNECTED) answers");
        c.consume("ECHO>");
        const std::string big(5000, 'v');
        c.send(big);
        t::check(c.waitFor(big, 10000), "5 kB both ways over the VARA byte stream");
        t::check(ta->sessions() == 1 && ta->stats().bytesOut >= 5000, "one session, bytes counted");
        t::Client c2(loop, a->host()->port());
        c2.waitFor("ready");
        c2.line("CONNECT K1ABC");
        t::check(c2.waitFor("ERR hf: VARA carries one connection at a time"), "a second connection is refused");
        c2.close();
        c.close();
        t::check(loop.runUntil([&]() { return echo.open() == 0 && ta->sessions() == 0; }, 5000), "both ends closed");
        t::check(ma->sent("DISCONNECT"), "closing sent DISCONNECT");
    }
    {
        t::Client c(loop, a->host()->port());
        c.waitFor("ready");
        c.line("CONNECT K1ABC");
        t::check(c.waitFor("ERR no answer"), "nobody answering: ERR");
        c.close();
    }
    // the modem goes away and comes back
    ma.reset();
    mb->other = 0;
    t::check(loop.runUntil([&]() { return !ta->up(); }, 5000), "the modem gone: transport down", ta->status());
    ma.reset(new FakeVara(loop, aCmd, aData));
    ma->other = mb.get();
    mb->other = ma.get();
    t::check(loop.runUntil([&]() { return ta->up() && ma->listening; }, 6000), "it comes back: up again by itself");
    {
        t::Client c(loop, a->host()->port());
        c.waitFor("ready");
        c.line("CONNECT N0CALL-7");
        t::check(c.waitFor("ECHO>", 5000), "and a new connection works");
        c.close();
    }
    loop.runFor(200);
    return t::summary("test_vara");
}
