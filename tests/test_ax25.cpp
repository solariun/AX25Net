// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   tests/test_ax25.cpp
//  Layer:  Tests (AX.25 sessions between stacks)
//
//  What this file does
//  -------------------
//  Stacks talking AX.25 connected mode through AX25Toolkit:
//    - over an in-memory KISS channel: a session to a service SSID, 6 kB
//      echoed back whole; five sessions at once (four from other SSIDs of
//      one station, one from a third station); both sides sending at once;
//      closing from either end; nobody on the SSID called (the call gives
//      up); a channel losing 20 % of its frames (everything still arrives,
//      in order);
//    - over KISS TCP through a KISS hub (two transports, as two programs
//      would be): a session and its data; the hub going away (sessions
//      closed, transports down) and coming back (they reconnect by
//      themselves, a new session works).
// ============================================================================
#include "Harness.h"
#include "stack/KissHub.h"
#include "stack/KissTransport.h"
#include "stack/Stack.h"

using namespace axn;

namespace {

std::unique_ptr<Stack> makeStack(Loop& loop, const std::string& call, KissParams p, const std::string& name = "mem") {
    std::unique_ptr<Stack> s(new Stack(loop));
    s->setCallsign(call);
    s->addTransport(std::unique_ptr<Transport>(new KissTransport(loop, name, p)));
    return s;
}

KissParams mem(const std::string& channel, double loss = 0) {
    KissParams p;
    p.mode = KissParams::Memory;
    p.channel = channel;
    p.loss = loss;
    p.txdelay = 0;
    p.t1 = 300;
    p.t2 = 20;
    p.n2 = 30;
    p.linkBaud = 1000000;  // (T1 from t1 alone)
    return p;
}

// Binds an echo service on `ssid`; streams kept in `held`.
void echo(Stack& s, int ssid, std::vector<StreamPtr>& held) {
    std::string e;
    s.bind(ssid, "echo", [&held](StreamPtr st) {
        held.push_back(st);
        Stream* r = st.get();
        st->onData = [r](const std::uint8_t* d, std::size_t n) { r->send(d, n); };
    }, e);
}

std::string pattern(std::size_t n, int seed) {
    std::string s;
    for (std::size_t i = 0; i < n; ++i) s += static_cast<char>((i * 7 + static_cast<std::size_t>(seed)) & 0xFF);
    return s;
}

struct Sink {
    std::string got;
    bool connected, closed;
    std::string why;
    Sink() : connected(false), closed(false) {}
    void attach(StreamPtr s) {
        s->onConnect = [this]() { connected = true; };
        s->onData = [this](const std::uint8_t* d, std::size_t n) { got.append(reinterpret_cast<const char*>(d), n); };
        s->onClose = [this](const std::string& w) {
            closed = true;
            why = w;
        };
    }
};

}  // namespace

int main() {
    t::quiet();
    Loop loop;
    std::string e;

    // ---------------- in memory
    {
        std::unique_ptr<Stack> a = makeStack(loop, "W1AW", mem("t1")), b = makeStack(loop, "N0CALL", mem("t1")), c = makeStack(loop, "K1ABC", mem("t1"));
        std::vector<StreamPtr> held;
        echo(*b, 7, held);
        loop.runFor(50);
        StreamPtr s = a->connect("N0CALL-7", "", e);
        t::check(s.get() != 0, "connect starts", e);
        Sink sink;
        sink.attach(s);
        t::check(loop.runUntil([&]() { return sink.connected; }, 3000), "session to N0CALL-7 connected");
        t::check(s->remote == "N0CALL-7" && s->local == "W1AW" && s->kind == "ax25", "addresses", s->local + " -> " + s->remote);
        t::check(held.size() == 1 && held[0]->local == "N0CALL-7" && held[0]->remote == "W1AW" && held[0]->incoming, "the service saw the call on its SSID");
        const std::string data = pattern(6000, 1);
        s->send(data);
        t::check(loop.runUntil([&]() { return sink.got.size() >= data.size(); }, 20000), "6 kB echoed back", std::to_string(sink.got.size()));
        t::check(sink.got == data, "whole and in order");
        t::check(s->backlog() == 0, "nothing left queued");

        // five sessions at once
        std::vector<StreamPtr> many;
        std::vector<Sink> sinks(5);
        for (int i = 0; i < 4; ++i) {
            many.push_back(a->connect("N0CALL-7", "", e, i + 1));
            sinks[static_cast<std::size_t>(i)].attach(many.back());
        }
        many.push_back(c->connect("N0CALL-7", "", e));
        sinks[4].attach(many.back());
        std::vector<std::string> sent;
        for (int i = 0; i < 5; ++i) {
            sent.push_back(pattern(1500, 10 + i));
            many[static_cast<std::size_t>(i)]->send(sent.back());  // (before connected: waits)
        }
        bool all = loop.runUntil([&]() {
            for (int i = 0; i < 5; ++i)
                if (sinks[static_cast<std::size_t>(i)].got.size() < 1500) return false;
            return true;
        }, 30000);
        bool same = true;
        for (int i = 0; i < 5; ++i) same = same && sinks[static_cast<std::size_t>(i)].got == sent[static_cast<std::size_t>(i)];
        t::check(all && same, "five sessions at once, 1.5 kB each, each its own data");
        t::check(many[0]->local == "W1AW-1" && many[3]->local == "W1AW-4" && many[4]->local == "K1ABC", "from W1AW-1..4 and K1ABC");
        t::check(b->transports()[0]->sessions() == 6, "N0CALL serves 6 sessions", std::to_string(b->transports()[0]->sessions()));

        // closing from each end
        many[0]->close();
        t::check(loop.runUntil([&]() { return sinks[0].closed && held[1]->closed(); }, 5000), "closed by the caller: both ends see it", sinks[0].why);
        held[2]->close();
        t::check(loop.runUntil([&]() { return sinks[1].closed; }, 5000), "closed by the service: the caller sees it", sinks[1].why);

        // both directions at once: N0CALL calls W1AW-5, both send
        std::vector<StreamPtr> aheld;
        echo(*a, 5, aheld);
        StreamPtr back = b->connect("W1AW-5", "", e);
        Sink bs;
        bs.attach(back);
        t::check(loop.runUntil([&]() { return bs.connected; }, 3000), "the other way: N0CALL -> W1AW-5");
        const std::string d2 = pattern(3000, 99);
        back->send(d2);
        t::check(loop.runUntil([&]() { return bs.got.size() >= d2.size(); }, 20000) && bs.got == d2, "3 kB the other way, echoed");

        // nobody on the SSID called
        KissParams quick = mem("t1");
        quick.n2 = 3;
        std::unique_ptr<Stack> q = makeStack(loop, "W2Q", quick);
        loop.runFor(20);
        StreamPtr nobody = q->connect("N0CALL-9", "", e);
        Sink ns;
        ns.attach(nobody);
        t::check(loop.runUntil([&]() { return ns.closed; }, 8000), "a call to an SSID nobody serves gives up", ns.why);
        t::check(!ns.connected, "it never connected");
    }

    // ---------------- a lossy channel
    {
        std::unique_ptr<Stack> a = makeStack(loop, "W1AW", mem("lossy", 0.2)), b = makeStack(loop, "N0CALL", mem("lossy", 0.2));
        std::vector<StreamPtr> held;
        echo(*b, 7, held);
        loop.runFor(20);
        StreamPtr s = a->connect("N0CALL-7", "", e);
        Sink sink;
        sink.attach(s);
        const std::string data = pattern(2000, 5);
        s->send(data);
        t::check(loop.runUntil([&]() { return sink.got.size() >= data.size() || sink.closed; }, 60000) && sink.got == data,
                 "20 % of frames lost: 2 kB still echoed whole and in order", std::to_string(sink.got.size()) + " " + sink.why);
    }

    // ---------------- KISS over TCP through a hub
    {
        std::unique_ptr<KissHub> hub(new KissHub(loop));
        hub->listen("127.0.0.1", 0, e);
        const int port = hub->port();
        KissParams p;
        p.mode = KissParams::Tcp;
        p.host = "127.0.0.1";
        p.port = port;
        p.txdelay = 0;
        p.t1 = 500;
        p.t2 = 20;
        p.retry = 1;
    p.linkBaud = 1000000;
        std::unique_ptr<Stack> a = makeStack(loop, "W1AW", p, "tcp"), b = makeStack(loop, "N0CALL", p, "tcp");
        std::vector<StreamPtr> held;
        echo(*b, 7, held);
        t::check(loop.runUntil([&]() { return a->transports()[0]->up() && b->transports()[0]->up() && hub->clients() == 2; }, 5000), "both stacks on the hub (KISS TCP)");
        StreamPtr s = a->connect("N0CALL-7", "", e);
        Sink sink;
        sink.attach(s);
        const std::string data = pattern(4000, 3);
        s->send(data);
        t::check(loop.runUntil([&]() { return sink.got.size() >= data.size(); }, 20000) && sink.got == data, "4 kB echoed over KISS TCP");
        t::check(a->transports()[0]->stats().framesOut > 10 && b->transports()[0]->stats().framesIn > 10, "frames counted",
                 std::to_string(a->transports()[0]->stats().framesOut));
        hub.reset();  // the TNC goes away
        t::check(loop.runUntil([&]() { return sink.closed && !a->transports()[0]->up(); }, 5000), "TNC gone: transport down, session closed", sink.why);
        hub.reset(new KissHub(loop));
        t::check(hub->listen("127.0.0.1", port, e), "the hub comes back on its port", e);
        t::check(loop.runUntil([&]() { return a->transports()[0]->up() && b->transports()[0]->up() && hub->clients() == 2; }, 8000), "both transports reconnect by themselves");
        StreamPtr s2 = a->connect("N0CALL-7", "", e);
        Sink sink2;
        sink2.attach(s2);
        s2->send("again\r");
        t::check(loop.runUntil([&]() { return sink2.got == "again\r"; }, 8000), "a new session after the reconnect");
    }
    return t::summary("test_ax25");
}
