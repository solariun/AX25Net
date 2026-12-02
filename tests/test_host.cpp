// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   tests/test_host.cpp
//  Layer:  Tests (host API, gateway, node, forwards, peer links)
//
//  What this file does
//  -------------------
//  Two stations (W1AW and N0CALL, made from INI text) on one in-memory
//  channel; N0CALL offers [service.echo] (SSID 7 to a local TCP echo
//  server).  Through W1AW's local TCP host API: CONNECT N0CALL-7 reaches
//  the echo service and back; data typed with the CONNECT line arrives;
//  closing the TCP side closes the far TCP service; a call nobody answers
//  is an ERR.  The node prompt on N0CALL lists the services and hands the
//  session to one (C echo).  A [forward] port on W1AW is a session to
//  N0CALL-7.  The peer link W1AW <-> N0CALL comes up by itself; a forward
//  and OPEN reach the echo service as channels on it; an unknown service
//  is refused.  LISTEN on N0CALL's API takes a call from W1AW's API.  UI
//  frames and the monitor.  STATUS.
// ============================================================================
#include "Harness.h"

using namespace axn;

int main() {
    t::quiet();
    Loop loop;
    t::Echo echo(loop, "ECHO>");
    std::unique_ptr<app::Station> b = t::station(loop, t::base("N0CALL", "h1") +
                                                           "[service.echo]\nssid = 7\ntarget = 127.0.0.1:" + std::to_string(echo.port()) +
                                                           "\ndescription = echoes what you send\n[peer.a]\ncall = W1AW-1\ndial = no\n");
    std::unique_ptr<app::Station> a = t::station(loop, t::base("W1AW", "h1") +
                                                           "[forward.direct]\nlisten = 127.0.0.1:0\nremote = N0CALL-7\n"
                                                           "[forward.viapeer]\nlisten = 127.0.0.1:0\npeer = b\nservice = echo\n"
                                                           "[peer.b]\ncall = N0CALL-1\nretry = 1\n");
    if (!a || !b) return t::summary("test_host");
    const int hostA = a->host()->port(), hostB = b->host()->port();

    // ---- CONNECT through the host API
    {
        t::Client c(loop, hostA);
        t::check(c.waitFor("AX25NET/1 W1AW ready"), "the API greets");
        c.line("MYCALL");
        t::check(c.waitFor("OK W1AW"), "MYCALL");
        c.line("CONNECT N0CALL-7");
        t::check(c.waitFor("OK CONNECTED N0CALL-7 air"), "CONNECT N0CALL-7");
        t::check(c.waitFor("ECHO>"), "the far TCP service answers");
        c.consume("ECHO>");
        c.send("hello over the air\r");
        t::check(c.waitFor("hello over the air\r") && c.got == "hello over the air\r", "data both ways");
        const std::string big(3000, 'z');
        c.send(big);
        t::check(c.waitFor(big, 15000), "3 kB through and back");
        c.close();
        t::check(loop.runUntil([&]() { return echo.open() == 0; }, 5000), "closing the API side closes the far service");
    }
    {
        t::Client c(loop, hostA);
        c.waitFor("ready");
        c.send("CONNECT N0CALL-7\r\nfast\r");
        t::check(c.waitFor("ECHO>fast\r"), "data typed with the CONNECT line arrives");
        c.close();
    }
    {
        t::Client c(loop, hostA);
        c.waitFor("ready");
        c.line("CONNECT N0CALL-12");
        t::check(c.waitFor("ERR ", 15000), "a call nobody answers: ERR");
        c.line("CONNECT");
        t::check(c.waitFor("ERR usage"), "CONNECT without a call");
        c.line("FROB");
        t::check(c.waitFor("ERR unknown command"), "an unknown command");
        c.line("HELP");
        t::check(c.waitFor("LISTEN <SSID>"), "HELP");
        c.close();
    }

    // ---- the node prompt
    {
        t::Client c(loop, hostA);
        c.waitFor("ready");
        c.line("CONNECT N0CALL");
        t::check(c.waitFor("AX25Net node N0CALL") && c.waitFor("echo       N0CALL-7") && c.waitFor("N0CALL> "), "the node greets and lists the services");
        c.send("I\r");
        t::check(c.waitFor("AX25Net station"), "I: about the station");
        c.send("c echo\r");
        t::check(c.waitFor("*** connected to echo") && c.waitFor("ECHO>"), "C echo hands the session over");
        c.consume("ECHO>");
        c.send("via the node\r");
        t::check(c.waitFor("via the node\r"), "and it echoes");
        c.close();
    }

    // ---- a forward port
    {
        t::Client c(loop, a->gateway()->forwardPort("direct"));
        t::check(c.waitFor("ECHO>"), "a forward port is a session to N0CALL-7");
        c.send("forwarded\n");
        t::check(c.waitFor("forwarded\n"), "and data flows");
        c.close();
    }

    // ---- the peer link
    t::check(loop.runUntil([&]() { return a->peers()->link("b")->state() == Link::Up && b->peers()->link("a")->state() == Link::Up; }, 8000), "the peer link comes up");
    {
        t::Client c(loop, a->gateway()->forwardPort("viapeer"));
        t::check(c.waitFor("ECHO>"), "a forward to a peer's service (a channel on the link)");
        c.send("channel one\r");
        t::check(c.waitFor("channel one\r"), "channel data");
        t::Client c2(loop, hostA);
        c2.waitFor("ready");
        c2.line("OPEN b echo");
        t::check(c2.waitFor("OK CONNECTED N0CALL-1 peer b") && c2.waitFor("ECHO>"), "OPEN b echo: a second channel at once");
        c2.consume("ECHO>");
        c2.send("channel two\r");
        c.send("one again\r");
        t::check(c2.waitFor("channel two\r") && c.waitFor("one again\r"), "both channels carry their own data");
        t::check(a->peers()->link("b")->channels() == 3, "three channels on one link (these two and the IRC servers' link)", std::to_string(a->peers()->link("b")->channels()));
        c.close();
        c2.close();
        t::Client c3(loop, hostA);
        c3.waitFor("ready");
        c3.line("OPEN b nosuch");
        t::check(c3.waitFor("ERR refused"), "an unknown service at the peer is refused");
        c3.line("STATUS");
        t::check(c3.waitFor("PEER b N0CALL-1 up") && c3.got.find("TRANSPORT air kiss-mem") != std::string::npos && c3.waitFor("\r\nOK\r\n"), "STATUS: transports, sessions, peers");
        c3.close();
    }

    // ---- LISTEN
    {
        t::Client l(loop, hostB);
        l.waitFor("ready");
        l.line("LISTEN 9");
        t::check(l.waitFor("OK LISTENING N0CALL-9"), "LISTEN 9");
        t::Client c(loop, hostA);
        c.waitFor("ready");
        c.line("CONNECT N0CALL-9");
        t::check(c.waitFor("OK CONNECTED N0CALL-9") && l.waitFor("CONNECTED W1AW air"), "a call to N0CALL-9 reaches the listening program");
        c.send("ping\r");
        t::check(l.waitFor("ping\r"), "data to the listener");
        l.send("pong\r");
        t::check(c.waitFor("pong\r"), "and back");
        l.close();
        t::check(c.waitClosed(5000), "the listener closing ends the caller's connection");
    }

    // ---- UI frames and the monitor
    {
        t::Client m(loop, hostB);
        m.waitFor("ready");
        m.line("MONITOR ON");
        t::check(m.waitFor("OK MONITOR ON"), "MONITOR ON");
        t::Client c(loop, hostA);
        c.waitFor("ready");
        c.line("UI * CQ hello everyone");
        t::check(c.waitFor("OK\r\n"), "UI sent");
        t::check(m.waitFor("UI air W1AW CQ F0 hello everyone"), "the other station's program sees the UI frame");
        t::check(m.got.find("MON air RX W1AW>CQ [UI]") != std::string::npos, "and the monitor line");
        m.close();
        c.close();
    }
    loop.runFor(100);
    return t::summary("test_host");
}
