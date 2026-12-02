// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   tests/speedx/test_speedx.cpp
//  Layer:  Tests (end to end over SpeedX, optional: make test-speedx)
//
//  What this file does
//  -------------------
//  Two AX25Net stations, each on its own SpeedX KISS TNC over TCP (as with
//  `speedx run`), the two SpeedX link engines on a simulated perfect
//  channel (the fixture of SpeedX's tests/test_kiss.cpp; simulated time
//  runs about 5x faster than the clock):
//    - N0CALL's host API calls N1CALL-7, N1CALL's gateway to a TCP echo
//      server: 1 kB both ways through SpeedX bursts;
//    - a station types at N1CALL's IRC SSID in chat mode and an IRC client
//      on N1CALL sees it.
//  Built only when SpeedX is there and built (SPEEDX=path, default
//  ../SpeedX); not part of `make test`.
// ============================================================================
#include "../Harness.h"
#include "link/Engine.h"
#include "link/Kiss.h"

using namespace axn;

namespace {

// Two engines on a perfect channel (every burst arrives whole at its end).
struct Pair {
    sxlink::Engine a, b;
    sxlink::KissTnc ta, tb;
    double now;
    double txEnd[2];
    std::vector<std::pair<double, std::pair<int, sxlink::Tx> > > air;
    static sxlink::Engine::Config cfg(const char* call) {
        sxlink::Engine::Config c;
        c.callsign = call;
        return c;
    }
    Pair() : a(cfg("N0CALL")), b(cfg("N1CALL")), ta(a), tb(b), now(0) { txEnd[0] = txEnd[1] = -1; }
    void step() {
        for (std::size_t k = 0; k < air.size();) {
            if (air[k].first > now) {
                ++k;
                continue;
            }
            const sxlink::Tx& tx = air[k].second.second;
            sxlink::Rx rx;
            rx.floor = tx.floor;
            rx.end = air[k].first;
            rx.burst.headerOk = true;
            rx.burst.header = tx.header;
            rx.burst.header.codewords = tx.isShort ? 0 : static_cast<int>(tx.codewords.size());
            rx.burst.codewords = tx.codewords;
            for (std::size_t i = 0; i < rx.burst.codewords.size(); ++i) rx.burst.codewords[i].ok = true;
            rx.burst.shortOk = tx.isShort;
            rx.burst.shortData = tx.shortData;
            rx.burst.snrDb = 20;
            (air[k].second.first ? a : b).heard(rx, now);
            air.erase(air.begin() + static_cast<long>(k));
        }
        sxlink::Engine* e[2] = {&a, &b};
        for (int i = 0; i < 2; ++i) {
            e[i]->carrier(false, now);
            sxlink::Tx tx;
            if (now >= txEnd[i] && e[i]->poll(now, tx)) {
                txEnd[i] = now + tx.duration;
                air.push_back(std::make_pair(txEnd[i], std::make_pair(i, tx)));
            }
        }
        ta.poll(0);
        tb.poll(0);
        now += 0.01;
    }
};

std::string station(const std::string& call, int port, const std::string& more) {
    return "[station]\ncallsign = " + call + "\n[host]\nlisten = 127.0.0.1:0\n[irc]\nlisten = 127.0.0.1:0\n[transport.speedx]\ntype = kiss-tcp\nport = " +
           std::to_string(port) + "\ntxdelay = 0\nt1 = 30000\nt3 = 600000\nwindow = 7\nmtu = 256\nretry = 1\n" + more;
}

}  // namespace

int main() {
    t::quiet();
    Loop loop;
    Pair pair;
    std::string e;
    t::check(pair.ta.listenTcp(0, e) && pair.tb.listenTcp(0, e), "two SpeedX KISS TNCs on TCP", e);
    int stepper = loop.every(2, [&pair]() { pair.step(); });
    t::Echo echo(loop, "ECHO>");
    std::unique_ptr<app::Station> a = t::station(loop, station("N0CALL", pair.ta.tcpPort(), ""));
    std::unique_ptr<app::Station> b = t::station(loop, station("N1CALL", pair.tb.tcpPort(), "[service.echo]\nssid = 7\ntarget = 127.0.0.1:" + std::to_string(echo.port()) + "\n"));
    if (!a || !b) return t::summary("test_speedx");
    t::check(loop.runUntil([&]() { return a->stack().transports()[0]->up() && b->stack().transports()[0]->up() && pair.ta.clients() == 1 && pair.tb.clients() == 1; }, 5000),
             "both stations on their SpeedX TNC");
    {
        t::Client c(loop, a->host()->port());
        c.waitFor("ready");
        c.line("CONNECT N1CALL-7");
        t::check(c.waitFor("OK CONNECTED N1CALL-7 speedx", 60000), "N0CALL calls N1CALL-7 over SpeedX");
        t::check(c.waitFor("ECHO>", 60000), "N1CALL's gateway answers");
        c.consume("ECHO>");
        std::string data;
        for (int i = 0; i < 1000; ++i) data += static_cast<char>('a' + i % 26);
        c.send(data);
        t::check(c.waitFor(data, 120000), "1 kB both ways through SpeedX bursts");
        c.close();
        loop.runFor(500);
    }
    {
        t::Client irc(loop, b->irc()->port());
        irc.line("NICK op");
        irc.line("USER op 0 * :op");
        irc.line("JOIN #ax25");
        irc.waitFor(" 366 ");
        t::Client term(loop, a->host()->port());
        term.waitFor("ready");
        term.line("CONNECT N1CALL-6");
        term.waitFor("OK CONNECTED", 60000);
        term.send("hello over speedx\r");
        t::check(irc.waitFor(":N0CALL!n0call@N0CALL.ax25 PRIVMSG #ax25 :hello over speedx", 120000), "chat-mode IRC over SpeedX");
        term.close();
        irc.close();
    }
    t::check(pair.ta.framesIn() > 0 && pair.tb.framesIn() > 0, "the TNCs carried the frames", std::to_string(pair.ta.framesIn()) + " / " + std::to_string(pair.tb.framesIn()));
    loop.cancel(stepper);
    return t::summary("test_speedx");
}
