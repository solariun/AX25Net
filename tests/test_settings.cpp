// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   tests/test_settings.cpp
//  Layer:  Tests (settings)
//
//  What this file does
//  -------------------
//  The INI file: defaults, a round trip (write, read back: the same
//  values, every key of every section present, values with # ; = and
//  spaces kept), named sections, --set style assignments, and the errors
//  a strict reader gives (unknown key or section, out of range, not a
//  choice, a bad section name) with their line numbers.
// ============================================================================
#include <cstdio>
#include <fstream>

#include "Harness.h"

using namespace axn;
using namespace axn::app;

int main() {
    t::quiet();
    Config d = Config::defaults();
    t::check(d.has("station") && d.has("irc") && d.has("transport.radio"), "defaults: fixed sections and [transport.radio]");
    t::check(d.get("transport.radio", "port") == "8001" && d.get("irc", "ssid") == "6" && d.get("host", "listen") == "127.0.0.1:8100", "defaults: SpeedX's KISS port, IRC on -6, host API 8100");

    Config c = Config::defaults();
    std::string e;
    t::check(c.set("irc", "motd", "Hi #ax25; a=b \\n line 2", e), "set a value with # ; =", e);
    t::check(c.set("irc", "channels", "#ax25,#hf,&local", e), "set channels");
    t::check(c.assign("transport.radio.port=8101", e), "assign transport.radio.port=8101", e);
    t::check(c.assign("transport.vara1.type=vara", e) && c.has("transport.vara1"), "assign makes [transport.vara1]", e);
    t::check(c.addSection("peer.w1aw", e) && c.set("peer.w1aw", "call", "W1AW-1", e), "a peer section");
    t::check(c.addSection("service.bbs", e) && c.addSection("forward.remote-bbs", e), "service and forward sections", e);

    const char* path = "/tmp/axn_test_settings.ini";
    t::check(c.write(path, e), "written", e);
    Config r;
    t::check(r.read(path, e), "read back", e);
    bool same = r.sections.size() == c.sections.size();
    int keys = 0;
    std::size_t nd = 0;
    const SectionDef* defs = sectionDefs(nd);
    for (std::size_t i = 0; i < c.sections.size(); ++i) {
        const SectionDef* sd = sectionDef(sectionType(c.sections[i].name));
        for (std::size_t k = 0; sd && k < sd->count; ++k) {
            ++keys;
            if (r.get(c.sections[i].name, sd->keys[k].name) != c.get(c.sections[i].name, sd->keys[k].name)) same = false;
        }
    }
    t::check(same, "the round trip keeps every value", std::to_string(keys) + " keys");
    t::check(r.get("irc", "motd") == "Hi #ax25; a=b \\n line 2", "the motd with # ; = is kept", r.get("irc", "motd"));
    t::check(r.num("transport.radio", "port") == 8101 && r.get("transport.vara1", "type") == "vara", "assigned values kept");
    // every key is written, defaults included
    std::ifstream f(path);
    std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    int written = 0;
    for (std::size_t i = 0; i < nd; ++i)
        for (std::size_t k = 0; k < defs[i].count; ++k)
            if (all.find(std::string("\n") + defs[i].keys[k].name + " = ") != std::string::npos) ++written;
    int total = 0;
    for (std::size_t i = 0; i < nd; ++i) total += static_cast<int>(defs[i].count);
    t::check(written == total, "every key of the schema is in the file", std::to_string(written) + "/" + std::to_string(total));
    // a second round trip is byte for byte the same
    Config r2;
    r2.parse(r.text(), e);
    t::check(r2.text() == r.text(), "text() is stable");

    // errors
    Config x;
    t::check(!x.parse("[station]\ncolour = blue\n", e) && e.find("line 2") != std::string::npos, "unknown key, with its line", e);
    t::check(!x.parse("[stations]\n", e), "unknown section", e);
    t::check(!x.parse("[transport.r]\nwindow = 9\n", e) && e.find("1 to 7") != std::string::npos, "window out of range", e);
    t::check(!x.parse("[transport.r]\ntype = ax25ip\n", e), "type not a choice", e);
    t::check(!x.parse("[irc]\nenabled = maybe\n", e), "a bool must be yes or no", e);
    t::check(!x.parse("[transport]\n", e), "[transport] needs a name", e);
    t::check(!x.parse("[transport.a b]\n", e), "a name has no spaces", e);
    t::check(!x.parse("callsign = X\n", e), "a key before any section", e);
    t::check(!x.parse("[station]\nnonsense\n", e), "a line without =", e);
    t::check(x.parse("# comment\n; another\n[station]\ncallsign = W1AW\n", e) && x.get("station", "callsign") == "W1AW", "comments", e);
    t::check(!x.assign("noequals", e) && !x.assign("irc=5", e), "assign needs section.key=value");
    Config missing;
    t::check(missing.read("/tmp/axn_no_such_file.ini", e) && missing.has("transport.radio"), "a missing file is the defaults");
    std::remove(path);
    return t::summary("test_settings");
}
