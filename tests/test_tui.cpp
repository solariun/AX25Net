// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   tests/test_tui.cpp
//  Layer:  Tests (the terminal interface)
//
//  What this file does
//  -------------------
//  The TUI offscreen (Graphicx TestScreen, 160 x 50), with a station on an
//  in-memory channel:
//    - the Station page: the transport and its state, the services;
//    - keys 1-5 change pages;
//    - the IRC page: a TCP client joins #ax25: it shows in the users and
//      channels tables and in the live view;
//    - the Settings page: one field for every key of every section in the
//      file; adding [peer.test] adds its six; Apply and save writes the
//      file (with the new section) and restarts the station;
//    - the Log page and the status bar.
// ============================================================================
#include <cstdio>
#include <fstream>

#include "Harness.h"
#include "app/Tui.h"

using namespace axn;
using namespace axn::app;

int main() {
    t::quiet();
    const char* path = "/tmp/axn_test_tui.ini";
    std::remove(path);
    Config cfg;
    std::string e;
    cfg.parse(t::base("W1AW", "tui") + "[service.bbs]\nssid = 7\ntarget = 127.0.0.1:1\n", e);
    Loop loop;
    gfx::ui::App app;
    Tui tui(app, loop, cfg, path);
    gfx::ui::TestScreen screen(app, 160, 50);
    loop.runFor(50);
    tui.tick();
    screen.frame();
    t::check(tui.station() != 0 && tui.startError().empty(), "the station started", tui.startError());
    t::check(screen.contains("AX25Net  W1AW"), "the title: callsign");
    t::check(screen.contains("Transports") && screen.contains("kiss-mem") && screen.contains("channel tui"), "Station page: the transport");
    t::check(screen.contains("up"), "and its state");
    t::check(screen.contains("W1AW-6") && screen.contains("W1AW-7") && screen.contains("bbs"), "the services and their addresses");
    t::check(screen.contains("ON AIR"), "status bar: on air");

    screen.key('2');
    tui.tick();
    screen.frame();
    t::check(tui.page() == 1 && screen.contains("Sessions (x closes"), "key 2: Sessions");

    t::Client c(loop, tui.station()->irc()->port());
    c.line("NICK alice");
    c.line("USER alice 0 * :Alice");
    c.line("JOIN #ax25");
    c.waitFor(" 366 ");
    c.line("PRIVMSG #ax25 :hello tui");
    loop.runFor(100);
    screen.key('3');
    tui.tick();
    screen.frame();
    t::check(tui.page() == 2 && screen.contains("Channels") && screen.contains("#ax25"), "key 3: IRC, the channels");
    t::check(screen.contains("alice") && screen.contains("tcp 127.0.0.1"), "the users table");
    t::check(screen.contains("[#ax25] <alice> hello tui"), "the live view");
    c.close();

    screen.key('4');
    tui.tick();
    screen.frame();
    int keys = 0;
    for (std::size_t i = 0; i < cfg.sections.size(); ++i) {
        const SectionDef* d = sectionDef(sectionType(cfg.sections[i].name));
        keys += d ? static_cast<int>(d->count) : 0;
    }
    t::check(tui.page() == 3 && tui.formKeys() == keys, "Settings: a field for every key of every section", std::to_string(tui.formKeys()) + "/" + std::to_string(keys));
    t::check(screen.contains("[station]") && screen.contains("callsign"), "the form shows the sections and keys");
    t::check(tui.addSection("peer.test", e), "add [peer.test]", e);
    tui.tick();
    t::check(tui.formKeys() == keys + 6, "its six keys appear", std::to_string(tui.formKeys()));
    t::check(!tui.addSection("bogus.x", e), "an unknown section type is refused", e);
    Config collected;
    t::check(tui.collect(collected, e) && collected.has("peer.test") && collected.get("station", "callsign") == "W1AW", "the form's values collect into a config", e);
    t::check(tui.apply(e), "Apply and save", e);
    std::ifstream f(path);
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    t::check(text.find("[peer.test]") != std::string::npos && text.find("callsign = W1AW") != std::string::npos, "the file has the new section");
    t::check(tui.station() != 0 && cfg.has("peer.test"), "the station restarted with it");
    tui.removeSection("peer.test");
    tui.tick();
    t::check(tui.formKeys() == keys, "remove it again");

    screen.key('5');
    tui.tick();
    screen.frame();
    t::check(tui.page() == 4 && screen.contains("W1AW started"), "key 5: the log");
    tui.shutdown();
    std::remove(path);
    return t::summary("test_tui");
}
