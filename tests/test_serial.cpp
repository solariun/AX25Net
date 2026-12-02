// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   tests/test_serial.cpp
//  Layer:  Tests (KISS over a serial port)
//
//  What this file does
//  -------------------
//  A station whose transport is kiss-serial on the slave side of a
//  pseudo-terminal pair (as a USB TNC, SpeedX's /tmp/speedx-kiss or a
//  Bluetooth bridge would be); on the master side the test plays the
//  other station with AX25Toolkit (Kiss over the master fd, a Router as
//  N0CALL):
//    - the transport opens the port and sends the KISS parameters
//      (TXDELAY, persistence, slot time);
//    - the station calls N0CALL through its host API: data both ways;
//    - N0CALL calls the station's gateway service W1AW-7: data both ways.
// ============================================================================
#include <fcntl.h>
#include <termios.h>
#if defined(__APPLE__)
#include <util.h>
#else
#include <pty.h>
#endif

#include "Harness.h"
#include "ax25lib.hpp"

using namespace axn;

int main() {
    t::quiet();
    int master = -1, slave = -1;
    char name[128] = {0};
    if (::openpty(&master, &slave, name, 0, 0) != 0) {
        t::check(false, "openpty");
        return t::summary("test_serial");
    }
    struct termios tio;
    ::tcgetattr(slave, &tio);
    ::cfmakeraw(&tio);
    ::tcsetattr(slave, TCSANOW, &tio);
    ::fcntl(master, F_SETFL, ::fcntl(master, F_GETFL, 0) | O_NONBLOCK);

    Loop loop;
    t::Echo echo(loop, "ECHO>");
    std::unique_ptr<app::Station> st = t::station(loop, "[station]\ncallsign = W1AW\n[host]\nlisten = 127.0.0.1:0\n[irc]\nlisten =\n"
                                                        "[transport.tnc]\ntype = kiss-serial\ndevice = " + std::string(name) +
                                                        "\nbaud = 19200\ntxdelay = 250\npersist = 100\nslottime = 50\nt1 = 500\nt2 = 20\nlink_baud = 1000000\n"
                                                        "[service.echo]\nssid = 7\ntarget = 127.0.0.1:" + std::to_string(echo.port()) + "\n");
    if (!st) return t::summary("test_serial");
    Transport* tr = st->stack().transports()[0];
    t::check(loop.runUntil([&]() { return tr->up(); }, 3000), "kiss-serial opens the pseudo-terminal", tr->status());

    // what the transport sent first: the KISS parameters
    std::vector<std::uint8_t> raw;
    loop.runUntil([&]() {
        std::uint8_t b[256];
        ssize_t n = ::read(master, b, sizeof b);
        if (n > 0) raw.insert(raw.end(), b, b + n);
        return raw.size() >= 9;
    }, 2000);
    ax25::kiss::Decoder dec;
    std::vector<ax25::kiss::Frame> params = raw.empty() ? std::vector<ax25::kiss::Frame>() : dec.feed(&raw[0], raw.size());
    bool txd = false, p = false, slot = false;
    for (std::size_t i = 0; i < params.size(); ++i) {
        if (params[i].command == ax25::kiss::Cmd::TxDelay && params[i].data.size() == 1 && params[i].data[0] == 25) txd = true;
        if (params[i].command == ax25::kiss::Cmd::Persistence && params[i].data.size() == 1 && params[i].data[0] == 100) p = true;
        if (params[i].command == ax25::kiss::Cmd::SlotTime && params[i].data.size() == 1 && params[i].data[0] == 5) slot = true;
    }
    t::check(txd && p && slot, "KISS parameters sent: TXDELAY 25, P 100, SLOTTIME 5", std::to_string(params.size()) + " frames");

    // the other station on the master side
    ax25::Kiss kiss;
    kiss.open_fd(master);
    ax25::Config cfg;
    cfg.mycall = ax25::Addr::make("N0CALL");
    cfg.txdelay = 0;
    cfg.t1_ms = 500;
    cfg.t2_ms = 20;
    cfg.baud = 1000000;
    ax25::Router router(kiss, cfg);
    std::vector<ax25::Connection*> accepted;
    router.listen([&accepted](ax25::Connection* c) {
        accepted.push_back(c);
        c->on_data = [c](const std::uint8_t* d, std::size_t n) { c->send(d, n); };
    });
    int poller = loop.every(5, [&router]() { router.poll(); });

    {
        t::Client c(loop, st->host()->port());
        c.waitFor("ready");
        c.line("CONNECT N0CALL");
        t::check(c.waitFor("OK CONNECTED N0CALL tnc"), "the station calls N0CALL over the serial TNC");
        const std::string data(2500, 's');
        c.send(data);
        t::check(c.waitFor(data, 15000), "2.5 kB echoed by N0CALL");
        c.close();
        t::check(loop.runUntil([&]() { return !accepted.empty() && accepted[0]->state() == ax25::Connection::State::DISCONNECTED; }, 5000), "closed at both ends");
    }
    {
        ax25::Connection* out = router.connect(ax25::Addr::make("W1AW-7"));
        std::string got;
        out->on_data = [&got](const std::uint8_t* d, std::size_t n) { got.append(reinterpret_cast<const char*>(d), n); };
        t::check(loop.runUntil([&]() { return out->connected(); }, 5000), "N0CALL calls W1AW-7 over the serial line");
        t::check(loop.runUntil([&]() { return got == "ECHO>"; }, 5000), "the gateway service answers", got);
        out->send("from the TNC side\r");
        t::check(loop.runUntil([&]() { return got.find("from the TNC side\r") != std::string::npos; }, 5000), "and echoes");
        out->disconnect();
        loop.runUntil([&]() { return !out->connected() && out->state() == ax25::Connection::State::DISCONNECTED; }, 5000);
        delete out;
    }
    loop.cancel(poller);
    for (std::size_t i = 0; i < accepted.size(); ++i) delete accepted[i];
    st.reset();
    ::close(slave);
    return t::summary("test_serial");
}
