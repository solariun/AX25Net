// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   tests/test_ip.cpp
//  Layer:  Tests (IP over AX.25)
//
//  What this file does
//  -------------------
//  IP over AX.25 without root: each station's "interface" is one end of a
//  datagram socket pair (the test holds the other, as the kernel would
//  hold a TUN device's):
//    - routes: parsing, errors, longest prefix wins;
//    - an IPv4 packet written on W1AW's side comes out unchanged on
//      N0CALL's, carried in a UI frame with PID 0xCC to the route's
//      callsign, and one back;
//    - no route, too big, not IPv4: dropped and counted;
//    - frames to another station are not taken.
//  (Opening a real TUN / utun device needs root: not run here.)
// ============================================================================
#include <sys/socket.h>

#include "Harness.h"
#include "ip/IpRouter.h"
#include "stack/KissTransport.h"

using namespace axn;

namespace {

std::vector<std::uint8_t> packet(const std::string& src, const std::string& dst, std::size_t size, std::uint8_t fill) {
    std::vector<std::uint8_t> p(size, fill);
    std::uint32_t s = 0, d = 0;
    parseIp(src, s);
    parseIp(dst, d);
    p[0] = 0x45;
    p[2] = static_cast<std::uint8_t>(size >> 8);
    p[3] = static_cast<std::uint8_t>(size & 0xFF);
    p[8] = 64;
    p[9] = 17;
    for (int i = 0; i < 4; ++i) {
        p[static_cast<std::size_t>(12 + i)] = static_cast<std::uint8_t>(s >> (24 - 8 * i));
        p[static_cast<std::size_t>(16 + i)] = static_cast<std::uint8_t>(d >> (24 - 8 * i));
    }
    return p;
}

std::unique_ptr<Stack> stack(Loop& loop, const std::string& call, const std::string& channel) {
    std::unique_ptr<Stack> s(new Stack(loop));
    s->setCallsign(call);
    KissParams p;
    p.mode = KissParams::Memory;
    p.channel = channel;
    p.txdelay = 0;
    s->addTransport(std::unique_ptr<Transport>(new KissTransport(loop, "air", p)));
    return s;
}

bool recvPacket(Loop& loop, int fd, std::vector<std::uint8_t>& out, int ms) {
    return loop.runUntil([&]() {
        std::uint8_t b[2048];
        ssize_t n = ::recv(fd, b, sizeof b, MSG_DONTWAIT);
        if (n > 0) out.assign(b, b + n);
        return n > 0;
    }, ms);
}

}  // namespace

int main() {
    t::quiet();
    // ---- routes
    std::vector<IpRoute> routes;
    std::string e;
    t::check(parseRoutes("44.0.0.2/32=N0CALL, 44.1.0.0/16=W2X-5@hf, 0.0.0.0/0=GATE", routes, e) && routes.size() == 3, "three routes parsed", e);
    t::check(routes[1].call == "W2X-5" && routes[1].via == "hf" && routes[1].mask == 0xFFFF0000u, "CALL@transport and the prefix");
    t::check(!parseRoutes("44.0.0.0/33=X", routes, e) && !parseRoutes("nonsense", routes, e) && !parseRoutes("1.2.3/8=X", routes, e), "bad routes refused");

    Loop loop;
    std::unique_ptr<Stack> a = stack(loop, "W1AW", "ip"), b = stack(loop, "N0CALL", "ip"), c = stack(loop, "K1ABC", "ip");
    int pa[2], pb[2];
    ::socketpair(AF_UNIX, SOCK_DGRAM, 0, pa);
    ::socketpair(AF_UNIX, SOCK_DGRAM, 0, pb);
    std::vector<IpRoute> ra, rb;
    parseRoutes("44.0.0.0/24=K1ABC, 44.0.0.2/32=N0CALL", ra, e);
    parseRoutes("44.0.0.1/32=W1AW", rb, e);
    IpRouter ia(*a, std::unique_ptr<PacketDevice>(new PairDevice(pa[0])), ra, "", 256);
    IpRouter ib(*b, std::unique_ptr<PacketDevice>(new PairDevice(pb[0])), rb, "", 256);
    ia.start();
    ib.start();
    std::uint32_t x = 0;
    parseIp("44.0.0.2", x);
    t::check(ia.route(x) && ia.route(x)->call == "N0CALL", "the longest prefix wins (44.0.0.2/32 over 44.0.0.0/24)");
    parseIp("44.0.0.9", x);
    t::check(ia.route(x) && ia.route(x)->call == "K1ABC", "the /24 for the rest");
    parseIp("10.0.0.1", x);
    t::check(ia.route(x) == 0, "no route for 10.0.0.1");

    int uiAtC = 0;
    c->onUi([&uiAtC](Transport&, const ax25::Frame& f) {
        if (f.pid == 0xCC) ++uiAtC;
    });
    loop.runFor(20);
    const std::vector<std::uint8_t> p1 = packet("44.0.0.1", "44.0.0.2", 120, 0xAB);
    ::send(pa[1], &p1[0], p1.size(), 0);
    std::vector<std::uint8_t> got;
    t::check(recvPacket(loop, pb[1], got, 3000) && got == p1, "a packet from W1AW's interface comes out of N0CALL's unchanged");
    t::check(ia.packetsOut() == 1 && ib.packetsIn() == 1, "counted out and in");
    t::check(uiAtC == 1, "K1ABC heard the UI frame (PID 0xCC) but it was not for it");
    const std::vector<std::uint8_t> p2 = packet("44.0.0.2", "44.0.0.1", 200, 0x11);
    ::send(pb[1], &p2[0], p2.size(), 0);
    got.clear();
    t::check(recvPacket(loop, pa[1], got, 3000) && got == p2, "and one back");

    // dropped
    const std::vector<std::uint8_t> big = packet("44.0.0.1", "44.0.0.2", 400, 1), noRoute = packet("44.0.0.1", "10.1.1.1", 60, 2);
    std::vector<std::uint8_t> v6(60, 0);
    v6[0] = 0x60;
    ::send(pa[1], &big[0], big.size(), 0);
    ::send(pa[1], &noRoute[0], noRoute.size(), 0);
    ::send(pa[1], &v6[0], v6.size(), 0);
    loop.runFor(200);
    t::check(ia.dropped() == 2 && ia.packetsOut() == 1, "too big and no route dropped (IPv6 ignored)", std::to_string(ia.dropped()));
    got.clear();
    t::check(!recvPacket(loop, pb[1], got, 300), "nothing more came out at N0CALL");
    ::close(pa[1]);
    ::close(pb[1]);
    return t::summary("test_ip");
}
