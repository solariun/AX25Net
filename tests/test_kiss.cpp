// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   tests/test_kiss.cpp
//  Layer:  Tests (KISS)
//
//  What this file does
//  -------------------
//  KISS framing as AX25Net uses it (AX25Toolkit's codec): FEND / FESC
//  escapes, frames split across reads and several in one read, bytes
//  before the first FEND, port and command nibbles; and the KISS hub: a
//  data frame from one TCP client reaches every other one unchanged, never
//  its sender, and KISS commands (TXDELAY ...) are not passed on.
// ============================================================================
#include "Harness.h"
#include "ax25lib.hpp"
#include "stack/KissHub.h"

using namespace axn;
namespace kiss = ax25::kiss;

int main() {
    t::quiet();
    // ---- framing
    std::vector<std::uint8_t> payload;
    for (int i = 0; i < 256; ++i) payload.push_back(static_cast<std::uint8_t>(i));
    std::vector<std::uint8_t> enc = kiss::encode(payload);
    t::check(enc.front() == kiss::FEND && enc.back() == kiss::FEND && enc[1] == 0x00, "frame starts FEND 00 and ends FEND");
    int fends = 0;
    for (std::size_t i = 1; i + 1 < enc.size(); ++i) fends += enc[i] == kiss::FEND;
    t::check(fends == 0 && enc.size() == payload.size() + 3 + 2, "FEND and FESC inside are escaped (2 bytes more)");
    kiss::Decoder d;
    std::vector<kiss::Frame> got = d.feed(&enc[0], enc.size());
    t::check(got.size() == 1 && got[0].data == payload, "decoded back unchanged");
    // byte by byte, with noise first and two frames back to back
    std::vector<std::uint8_t> two;
    const char noise[] = "cmd:";
    two.insert(two.end(), noise, noise + 4);
    std::vector<std::uint8_t> a = kiss::encode(std::vector<std::uint8_t>(10, 0xC0), kiss::Cmd::Data, 3);
    std::vector<std::uint8_t> b = kiss::encode(std::vector<std::uint8_t>(5, 0xDB), kiss::Cmd::TxDelay, 0);
    two.insert(two.end(), a.begin(), a.end());
    two.insert(two.end(), b.begin(), b.end());
    kiss::Decoder d2;
    int raw = 0;
    d2.set_on_raw([&raw](std::uint8_t) { ++raw; });
    std::vector<kiss::Frame> all;
    for (std::size_t i = 0; i < two.size(); ++i) {
        std::vector<kiss::Frame> f = d2.feed(&two[i], 1);
        all.insert(all.end(), f.begin(), f.end());
    }
    t::check(raw == 4, "bytes before the first FEND are not a frame", std::to_string(raw));
    t::check(all.size() == 2, "two frames, one byte at a time", std::to_string(all.size()));
    if (all.size() == 2) {
        t::check(all[0].port == 3 && all[0].command == kiss::Cmd::Data && all[0].data == std::vector<std::uint8_t>(10, 0xC0), "port 3 data frame of FENDs");
        t::check(all[1].command == kiss::Cmd::TxDelay && all[1].data == std::vector<std::uint8_t>(5, 0xDB), "TXDELAY command of FESCs");
    }

    // ---- the hub
    Loop loop;
    KissHub hub(loop);
    std::string e;
    t::check(hub.listen("127.0.0.1", 0, e), "hub listens", e);
    t::Client c1(loop, hub.port()), c2(loop, hub.port()), c3(loop, hub.port());
    t::check(loop.runUntil([&]() { return hub.clients() == 3; }, 3000), "three clients");
    std::vector<std::uint8_t> f = kiss::encode(payload);
    std::vector<std::uint8_t> cmd = kiss::encode(std::vector<std::uint8_t>(1, 30), kiss::Cmd::TxDelay);
    c1.send(std::string(cmd.begin(), cmd.end()) + std::string(f.begin(), f.end()));
    const std::string want(f.begin(), f.end());
    t::check(c2.waitFor(want) && c3.waitFor(want), "a frame reaches the other clients");
    loop.runFor(100);
    t::check(c2.got == want && c3.got == want, "unchanged, and the command was not passed on");
    t::check(c1.got.empty(), "never back to its sender");
    t::check(hub.frames() == 1, "the hub counted one frame");
    c2.close();
    t::check(loop.runUntil([&]() { return hub.clients() == 2; }, 3000), "a client leaving is noticed");
    return t::summary("test_kiss");
}
