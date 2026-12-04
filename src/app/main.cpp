// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/app/main.cpp
//  Layer:  Program (ax25net)
//
//  What this file does
//  -------------------
//  The ax25net program:
//      ax25net run     the station, headless (a daemon: logs to stderr and
//                      log_file; SIGINT / SIGTERM stop it)
//      ax25net tui     the station in a terminal interface
//      ax25net config  print the settings in force (the INI, every key)
//      ax25net keys    every section and key: default, range, meaning
//      ax25net hub     a KISS-over-TCP hub: a pretend radio channel
//  Options: --config PATH, --set SECTION.KEY=VALUE (repeatable),
//  --callsign CALL, --save (write the settings back), --for SECONDS (run
//  stops after), --listen HOST:PORT (hub, default 127.0.0.1:8001).
// ============================================================================
#include <signal.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "app/Config.h"
#include "app/Station.h"
#include "app/Tui.h"
#include "core/Log.h"
#include "core/Text.h"
#include "stack/KissHub.h"

using namespace axn;

namespace {

Loop* g_loop = 0;
void onSignal(int) {
    if (g_loop) g_loop->stop();
}

void usage() {
    std::printf(
        "ax25net - an AX.25 / TCP-IP / IRC network stack for amateur radio\n\n"
        "usage: ax25net [run|tui|config|keys|hub|version|help] [options]\n\n"
        "  run       the station, headless (the default)\n"
        "  tui       the station in a terminal interface\n"
        "  config    print the settings in force (every key)\n"
        "  keys      every setting: default, range, meaning (keys-md: as Markdown tables)\n"
        "  hub       a KISS-over-TCP hub (a pretend radio channel for stacks on one machine)\n\n"
        "options:\n"
        "  --config PATH          settings file (default ~/.config/ax25net/ax25net.ini, or AX25NET_CONFIG)\n"
        "  --set SECTION.KEY=VAL  change a setting (repeatable), e.g. --set irc.ssid=6\n"
        "  --callsign CALL        the same as --set station.callsign=CALL\n"
        "  --save                 write the settings (with the changes) to the file\n"
        "  --for SECONDS          run: stop after this long\n"
        "  --listen HOST:PORT     hub: where to listen (default 127.0.0.1:8001)\n"
        "  -t, --truecolor        tui: 24-bit colors (default)\n"
        "  --256                  tui: the xterm 256-color palette (older terminals, slow links)\n");
}

// The configuration reference as Markdown tables (README.md is made with it).
void keysMarkdown() {
    std::size_t n = 0;
    const app::SectionDef* d = app::sectionDefs(n);
    for (std::size_t i = 0; i < n; ++i) {
        std::printf("#### `[%s%s]` - %s\n\n| Key | Default | Values | Meaning |\n|---|---|---|---|\n", d[i].type, d[i].repeated ? ".NAME" : "", d[i].help);
        for (std::size_t k = 0; k < d[i].count; ++k) {
            const app::KeyDef& kd = d[i].keys[k];
            std::string range = "text";
            if (kd.kind == app::Int) range = std::to_string(kd.min) + " to " + std::to_string(kd.max);
            if (kd.kind == app::Bool) range = "yes / no";
            if (kd.kind == app::Choice) range = std::string(kd.choices);
            for (std::size_t p; (p = range.find('|')) != std::string::npos;) range.replace(p, 1, ", ");
            std::string help = kd.help;
            for (std::size_t p; (p = help.find('|')) != std::string::npos;) help.replace(p, 1, "/");
            const std::string def = *kd.value ? std::string("`") + kd.value + "`" : std::string("(empty)");
            std::printf("| `%s` | %s | %s | %s |\n", kd.name, def.c_str(), range.c_str(), help.c_str());
        }
        std::printf("\n");
    }
}

void keys() {
    std::size_t n = 0;
    const app::SectionDef* d = app::sectionDefs(n);
    for (std::size_t i = 0; i < n; ++i) {
        std::printf("[%s%s]  %s\n", d[i].type, d[i].repeated ? ".NAME" : "", d[i].help);
        for (std::size_t k = 0; k < d[i].count; ++k) {
            const app::KeyDef& kd = d[i].keys[k];
            std::string range;
            if (kd.kind == app::Int) range = " (" + std::to_string(kd.min) + ".." + std::to_string(kd.max) + ")";
            if (kd.kind == app::Bool) range = " (yes/no)";
            if (kd.kind == app::Choice) range = std::string(" (") + kd.choices + ")";
            std::printf("  %-16s = %-22s %s%s\n", kd.name, kd.value, kd.help, range.c_str());
        }
        std::printf("\n");
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::string cmd = "run", configArg, listen = "127.0.0.1:8001";
    std::vector<std::string> sets;
    bool save = false, trueColor = true;
    long forSeconds = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const bool more = i + 1 < argc;
        if (a == "--config" && more) configArg = argv[++i];
        else if (a == "--set" && more) sets.push_back(argv[++i]);
        else if (a == "--callsign" && more) sets.push_back(std::string("station.callsign=") + argv[++i]);
        else if (a == "--save") save = true;
        else if (a == "--for" && more) toInt(argv[++i], forSeconds);
        else if (a == "--listen" && more) listen = argv[++i];
        else if (a == "-t" || a == "--truecolor") trueColor = true;
        else if (a == "--256") trueColor = false;
        else if (a == "-h" || a == "--help" || a == "help") cmd = "help";
        else if (a == "--version" || a == "version") cmd = "version";
        else if (a[0] != '-' && i == 1) cmd = a;
        else {
            std::fprintf(stderr, "ax25net: unknown argument \"%s\" (ax25net help)\n", a.c_str());
            return 2;
        }
    }
    if (cmd == "help") {
        usage();
        return 0;
    }
    if (cmd == "version") {
        std::printf("ax25net 0.1 (AX25Net, MIT)\n");
        return 0;
    }
    if (cmd == "keys") {
        keys();
        return 0;
    }
    if (cmd == "keys-md") {
        keysMarkdown();
        return 0;
    }
    ::signal(SIGPIPE, SIG_IGN);

    if (cmd == "hub") {
        Loop loop;
        KissHub hub(loop);
        std::string host, err;
        int port = 0;
        if (!hostPort(listen, host, port) || !hub.listen(host, port, err)) {
            std::fprintf(stderr, "ax25net hub: %s\n", err.empty() ? "--listen HOST:PORT" : err.c_str());
            return 1;
        }
        g_loop = &loop;
        ::signal(SIGINT, onSignal);
        ::signal(SIGTERM, onSignal);
        std::printf("KISS hub on %s:%d\n", host.c_str(), hub.port());
        std::fflush(stdout);
        loop.run();
        return 0;
    }

    const std::string path = app::configPath(configArg);
    app::Config cfg;
    std::string err;
    if (!cfg.read(path, err)) {
        std::fprintf(stderr, "ax25net: %s\n", err.c_str());
        return 1;
    }
    for (std::size_t i = 0; i < sets.size(); ++i)
        if (!cfg.assign(sets[i], err)) {
            std::fprintf(stderr, "ax25net: --set %s\n", err.c_str());
            return 2;
        }
    if (save) {
        if (!cfg.write(path, err)) {
            std::fprintf(stderr, "ax25net: %s\n", err.c_str());
            return 1;
        }
        std::fprintf(stderr, "ax25net: settings written to %s\n", path.c_str());
    }
    if (cmd == "config") {
        std::printf("# %s\n%s", path.c_str(), cfg.text().c_str());
        return 0;
    }
    if (cmd == "tui") return app::runTui(cfg, path, trueColor);
    if (cmd != "run") {
        std::fprintf(stderr, "ax25net: unknown command \"%s\" (ax25net help)\n", cmd.c_str());
        return 2;
    }

    Loop loop;
    app::Station station(loop, cfg);
    if (!station.start(err)) {
        std::fprintf(stderr, "ax25net: %s\n", err.c_str());
        return 1;
    }
    g_loop = &loop;
    ::signal(SIGINT, onSignal);
    ::signal(SIGTERM, onSignal);
    if (forSeconds > 0) loop.after(static_cast<int>(forSeconds * 1000), [&loop]() { loop.stop(); });
    loop.run();
    log::info("station", "stopping");
    station.stop();
    return 0;
}
