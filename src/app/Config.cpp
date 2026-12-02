// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/app/Config.cpp
//  Layer:  Program (settings)
//
//  What this file does
//  -------------------
//  Config.h: the schema tables, and INI reading and writing.
// ============================================================================
#include "app/Config.h"

#include <sys/stat.h>

#include <cstdlib>
#include <fstream>
#include <sstream>

#include "core/Text.h"

namespace axn {
namespace app {

namespace {

#define N(a) (sizeof(a) / sizeof((a)[0]))

const KeyDef kStation[] = {
    {"callsign", "N0CALL", Text, "", 0, 0, "your callsign (with an SSID if you want one); every service answers on an SSID of it"},
    {"description", "AX25Net station", Text, "", 0, 0, "a line about the station (node prompt, IRC server description)"},
    {"log_level", "info", Choice, "debug|info|warn|error", 0, 0, "the least important log lines kept"},
    {"log_file", "", Text, "", 0, 0, "also append the log to this file (empty: none)"},
    {"monitor", "no", Bool, "", 0, 0, "log every AX.25 frame heard and sent"},
};
const KeyDef kHost[] = {
    {"enabled", "yes", Bool, "", 0, 0, "the local host API for other programs (docs/PROTOCOLS.md 1)"},
    {"listen", "127.0.0.1:8100", Text, "", 0, 0, "address:port it listens on (keep it on 127.0.0.1: it can send with your callsign)"},
    {"max_clients", "16", Int, "", 1, 1000, "programs connected at once"},
};
const KeyDef kNode[] = {
    {"enabled", "yes", Bool, "", 0, 0, "a prompt on the plain callsign (S services, C <service>, I info, B bye)"},
    {"greeting", "", Text, "", 0, 0, "first line a station sees (empty: \"AX25Net node CALL\")"},
    {"info", "", Text, "", 0, 0, "what I (info) shows"},
};
const KeyDef kIrc[] = {
    {"enabled", "yes", Bool, "", 0, 0, "the IRC server"},
    {"server_name", "", Text, "", 0, 0, "its name (empty: callsign.ax25net, lower case)"},
    {"network", "AX25Net", Text, "", 0, 0, "network name shown to clients"},
    {"description", "AX25Net IRC over amateur radio", Text, "", 0, 0, "server description (WHOIS, links)"},
    {"listen", "127.0.0.1:6667", Text, "", 0, 0, "local TCP address:port for IRC clients (empty: none)"},
    {"ssid", "6", Int, "", -1, 15, "SSID stations connect to over the air (-1: none; also \"C irc\" at the node)"},
    {"ax25_mode", "auto", Choice, "auto|irc|chat", 0, 0, "over the air: chat (a packet terminal: callsign = nick, /commands), irc (an IRC client), auto (decided by the first line)"},
    {"motd", "Welcome to AX25Net IRC. 73!", Text, "", 0, 0, "message of the day (\\n between lines)"},
    {"password", "", Text, "", 0, 0, "server password (PASS) for IRC clients (empty: none; chat-mode stations are not asked)"},
    {"channels", "#ax25", Text, "", 0, 0, "channels that always exist, comma-separated"},
    {"default_channel", "#ax25", Text, "", 0, 0, "the channel chat-mode stations join first (empty: none)"},
    {"max_users", "64", Int, "", 1, 100000, "users on the network seen from here"},
    {"max_channels", "10", Int, "", 1, 1000, "channels one user may be in"},
    {"nick_length", "16", Int, "", 9, 64, "longest nick"},
    {"topic_length", "300", Int, "", 10, 1000, "longest topic"},
    {"ping_seconds", "120", Int, "", 10, 3600, "idle TCP clients are pinged after this, dropped after twice (none over the air)"},
    {"link", "yes", Bool, "", 0, 0, "join channels with the IRC servers of peers whose irc = yes"},
};
const KeyDef kLink[] = {
    {"ssid", "1", Int, "", -1, 15, "SSID peer stations link to (-1: no peer links)"},
    {"accept_unknown", "no", Bool, "", 0, 0, "accept links from stations not listed as [peer.NAME]"},
};
const KeyDef kIp[] = {
    {"enabled", "no", Bool, "", 0, 0, "IPv4 over AX.25 (UI frames, PID 0xCC) on a TUN interface: needs root"},
    {"device", "", Text, "", 0, 0, "interface name (Linux: ax0 by default; macOS: utunN, empty = the next free)"},
    {"address", "44.0.0.1", Text, "", 0, 0, "this station's IPv4 address"},
    {"netmask", "255.255.255.0", Text, "", 0, 0, "the radio network's netmask"},
    {"mtu", "256", Int, "", 68, 1500, "largest IP packet (one UI frame)"},
    {"via", "", Text, "", 0, 0, "transport for packets (empty: every KISS transport that is up)"},
    {"routes", "", Text, "", 0, 0, "NET/BITS=CALL[@transport], comma-separated (44.0.0.2/32=W1AW)"},
    {"configure", "yes", Bool, "", 0, 0, "give the interface its address with ip / ifconfig"},
};
const KeyDef kTransport[] = {
    {"type", "kiss-tcp", Choice, "kiss-tcp|kiss-serial|kiss-mem|vara", 0, 0, "kiss-tcp (SpeedX, Direwolf, VARA's KISS port), kiss-serial (a TNC, a pty), kiss-mem (in-process test channel), vara (VARA HF/FM host interface)"},
    {"enabled", "yes", Bool, "", 0, 0, "use this transport"},
    {"host", "127.0.0.1", Text, "", 0, 0, "kiss-tcp, vara: the TNC's or modem's address"},
    {"port", "8001", Int, "", 1, 65535, "kiss-tcp: KISS port (SpeedX, Direwolf 8001); vara: command port (8300)"},
    {"data_port", "0", Int, "", 0, 65535, "vara: data port (0: port + 1)"},
    {"device", "/dev/ttyUSB0", Text, "", 0, 0, "kiss-serial: serial port or pseudo-terminal (/tmp/speedx-kiss)"},
    {"baud", "9600", Int, "", 300, 4000000, "kiss-serial: line speed"},
    {"channel", "air", Text, "", 0, 0, "kiss-mem: channel name (stacks on one name hear each other)"},
    {"loss", "0", Int, "", 0, 90, "kiss-mem: percent of frames lost (tests)"},
    {"kiss_port", "0", Int, "", 0, 15, "KISS port (multi-port TNCs)"},
    {"mtu", "128", Int, "", 16, 2048, "AX.25: largest I-frame information field (bytes)"},
    {"window", "3", Int, "", 1, 7, "AX.25: I-frames in flight (K)"},
    {"t1", "3000", Int, "", 100, 600000, "AX.25: retry timer, ms (grows with window x mtu / link_baud)"},
    {"t2", "200", Int, "", 0, 60000, "AX.25: acknowledgement delay, ms"},
    {"t3", "60000", Int, "", 1000, 3600000, "AX.25: idle link check, ms"},
    {"n2", "10", Int, "", 1, 100, "AX.25: retries before the link fails"},
    {"txdelay", "300", Int, "", 0, 2550, "KISS TX delay, ms (also the wait after hearing a frame before answering)"},
    {"persist", "63", Int, "", 0, 255, "KISS persistence (p = (P+1)/256)"},
    {"slottime", "100", Int, "", 0, 2550, "KISS slot time, ms"},
    {"link_baud", "1200", Int, "", 50, 10000000, "the radio's bit rate (for T1)"},
    {"digis", "", Text, "", 0, 0, "digipeater path for sessions, comma-separated (RELAY,WIDE1-1)"},
    {"retry", "5", Int, "", 1, 3600, "seconds between reconnects while the TNC or modem is away"},
    {"bandwidth", "2300", Text, "", 0, 0, "vara HF: 500, 2300 or 2750 (empty: not sent, VARA FM)"},
    {"vara_listen", "yes", Bool, "", 0, 0, "vara: answer calls (LISTEN ON)"},
    {"connect_timeout", "120", Int, "", 5, 3600, "vara: seconds a call may take"},
    {"vara_init", "", Text, "", 0, 0, "vara: more commands after MYCALL, separated by ; (COMPRESSION OFF; CHAT OFF)"},
};
const KeyDef kService[] = {
    {"enabled", "yes", Bool, "", 0, 0, "offer this service"},
    {"ssid", "7", Int, "", -1, 15, "SSID stations connect to (-1: by name only)"},
    {"target", "127.0.0.1:23", Text, "", 0, 0, "the local TCP service (host:port)"},
    {"banner", "", Text, "", 0, 0, "a line sent to the station first (empty: none)"},
    {"description", "", Text, "", 0, 0, "shown by the node's S list"},
    {"by_name", "yes", Bool, "", 0, 0, "the node prompt (C NAME) and peer links may open it by name"},
};
const KeyDef kForward[] = {
    {"enabled", "yes", Bool, "", 0, 0, "use this forward"},
    {"listen", "127.0.0.1:2323", Text, "", 0, 0, "local address:port; each connection becomes a session"},
    {"remote", "", Text, "", 0, 0, "the station's service (W1AW-7) ..."},
    {"via", "", Text, "", 0, 0, "... on this transport (empty: the first up)"},
    {"peer", "", Text, "", 0, 0, "or: a peer link's name ..."},
    {"service", "", Text, "", 0, 0, "... and the service at that peer (by name)"},
};
const KeyDef kPeer[] = {
    {"enabled", "yes", Bool, "", 0, 0, "use this peer"},
    {"call", "", Text, "", 0, 0, "the peer's link address (its callsign and link SSID: W1AW-1)"},
    {"via", "", Text, "", 0, 0, "transport (empty: the first up)"},
    {"dial", "yes", Bool, "", 0, 0, "we call it (no: we wait for its call)"},
    {"retry", "30", Int, "", 1, 86400, "seconds between calls while the link is down"},
    {"irc", "yes", Bool, "", 0, 0, "relay IRC over this link (with [irc] link = yes)"},
};

const SectionDef kSections[] = {
    {"station", false, kStation, N(kStation), "The station"},
    {"host", false, kHost, N(kHost), "Local host API (other programs open sessions through it)"},
    {"node", false, kNode, N(kNode), "Node prompt on the plain callsign"},
    {"irc", false, kIrc, N(kIrc), "IRC server"},
    {"link", false, kLink, N(kLink), "Peer links (station to station)"},
    {"ip", false, kIp, N(kIp), "IP over AX.25"},
    {"transport", true, kTransport, N(kTransport), "A way to the air: [transport.NAME]"},
    {"service", true, kService, N(kService), "Gateway: an SSID to a local TCP service: [service.NAME]"},
    {"forward", true, kForward, N(kForward), "Forward: a local TCP port to a remote service: [forward.NAME]"},
    {"peer", true, kPeer, N(kPeer), "A peer station to link with: [peer.NAME]"},
};

bool validName(const std::string& n) {
    if (n.empty() || n.size() > 32) return false;
    for (std::size_t i = 0; i < n.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(n[i]);
        if (!(std::isalnum(c) || c == '-' || c == '_')) return false;
    }
    return true;
}

}  // namespace

const SectionDef* sectionDefs(std::size_t& count) {
    count = N(kSections);
    return kSections;
}

const SectionDef* sectionDef(const std::string& type) {
    for (std::size_t i = 0; i < N(kSections); ++i)
        if (type == kSections[i].type) return &kSections[i];
    return 0;
}

std::string sectionType(const std::string& s) { return s.substr(0, s.find('.')); }
std::string sectionName(const std::string& s) {
    const std::size_t d = s.find('.');
    return d == std::string::npos ? std::string() : s.substr(d + 1);
}

const KeyDef* keyDef(const std::string& section, const std::string& key) {
    const SectionDef* d = sectionDef(sectionType(section));
    if (!d) return 0;
    for (std::size_t i = 0; i < d->count; ++i)
        if (key == d->keys[i].name) return &d->keys[i];
    return 0;
}

std::vector<std::string> choicesOf(const KeyDef& k) { return split(k.choices, '|'); }

bool validValue(const KeyDef& k, const std::string& v, std::string& error) {
    if (k.kind == Int) {
        long n = 0;
        if (!toInt(v, n) || n < k.min || n > k.max) {
            error = std::string(k.name) + " = \"" + v + "\": a whole number from " + std::to_string(k.min) + " to " + std::to_string(k.max);
            return false;
        }
    } else if (k.kind == Bool) {
        const std::string l = lower(trim(v));
        if (!(l == "yes" || l == "no" || l == "true" || l == "false" || l == "on" || l == "off" || l == "1" || l == "0")) {
            error = std::string(k.name) + " = \"" + v + "\": yes or no";
            return false;
        }
    } else if (k.kind == Choice) {
        std::vector<std::string> c = choicesOf(k);
        bool ok = false;
        for (std::size_t i = 0; i < c.size(); ++i) ok = ok || c[i] == trim(v);
        if (!ok) {
            error = std::string(k.name) + " = \"" + v + "\": one of " + k.choices;
            return false;
        }
    }
    return true;
}

Config Config::defaults() {
    Config c;
    std::size_t n = 0;
    const SectionDef* d = sectionDefs(n);
    for (std::size_t i = 0; i < n; ++i)
        if (!d[i].repeated) {
            Section s;
            s.name = d[i].type;
            c.sections.push_back(s);
        }
    Section t;
    t.name = "transport.radio";
    c.sections.push_back(t);
    return c;
}

Config::Section* Config::find(const std::string& name) {
    for (std::size_t i = 0; i < sections.size(); ++i)
        if (sections[i].name == name) return &sections[i];
    return 0;
}

const Config::Section* Config::find(const std::string& name) const {
    for (std::size_t i = 0; i < sections.size(); ++i)
        if (sections[i].name == name) return &sections[i];
    return 0;
}

bool Config::has(const std::string& s) const { return find(s) != 0; }

bool Config::addSection(const std::string& name, std::string& error) {
    const SectionDef* d = sectionDef(sectionType(name));
    if (!d) {
        error = "unknown section [" + name + "]";
        return false;
    }
    if (d->repeated != (name.find('.') != std::string::npos) || (d->repeated && !validName(sectionName(name)))) {
        error = d->repeated ? "[" + name + "]: " + d->type + ".NAME (letters, digits, - and _)" : "[" + name + "] takes no name";
        return false;
    }
    if (has(name)) {
        error = "[" + name + "] twice";
        return false;
    }
    Section s;
    s.name = name;
    sections.push_back(s);
    return true;
}

void Config::removeSection(const std::string& name) {
    for (std::size_t i = 0; i < sections.size(); ++i)
        if (sections[i].name == name) {
            sections.erase(sections.begin() + static_cast<long>(i));
            return;
        }
}

std::vector<std::string> Config::named(const std::string& type) const {
    std::vector<std::string> v;
    for (std::size_t i = 0; i < sections.size(); ++i)
        if (sectionType(sections[i].name) == type && sections[i].name.find('.') != std::string::npos) v.push_back(sectionName(sections[i].name));
    return v;
}

std::string Config::get(const std::string& section, const std::string& key) const {
    const Section* s = find(section);
    if (s) {
        std::map<std::string, std::string>::const_iterator v = s->values.find(key);
        if (v != s->values.end()) return v->second;
    }
    const KeyDef* k = keyDef(section, key);
    return k ? k->value : std::string();
}

long Config::num(const std::string& section, const std::string& key) const {
    long n = 0;
    toInt(get(section, key), n);
    return n;
}

bool Config::yes(const std::string& section, const std::string& key) const { return truthy(get(section, key)); }

bool Config::set(const std::string& section, const std::string& key, const std::string& value, std::string& error) {
    const KeyDef* k = keyDef(section, key);
    if (!k) {
        error = "unknown setting " + section + "." + key;
        return false;
    }
    if (!validValue(*k, value, error)) {
        error = section + "." + error;
        return false;
    }
    if (!has(section) && !addSection(section, error)) return false;
    find(section)->values[key] = trim(value);
    return true;
}

bool Config::assign(const std::string& dotted, std::string& error) {
    const std::size_t eq = dotted.find('=');
    const std::string left = trim(dotted.substr(0, eq));
    const std::size_t dot = left.rfind('.');
    if (eq == std::string::npos || dot == std::string::npos) {
        error = "\"" + dotted + "\": section.key=value";
        return false;
    }
    return set(left.substr(0, dot), left.substr(dot + 1), dotted.substr(eq + 1), error);
}

bool Config::parse(const std::string& text, std::string& error) {
    sections.clear();
    std::istringstream in(text);
    std::string line, current;
    int n = 0;
    while (std::getline(in, line)) {
        ++n;
        const std::string t = trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';') continue;
        const std::string where = "line " + std::to_string(n) + ": ";
        if (t[0] == '[') {
            if (t[t.size() - 1] != ']') {
                error = where + "\"" + t + "\": [section]";
                return false;
            }
            current = trim(t.substr(1, t.size() - 2));
            if (!has(current) && !addSection(current, error)) {
                error = where + error;
                return false;
            }
            continue;
        }
        const std::size_t eq = t.find('=');
        if (eq == std::string::npos) {
            error = where + "\"" + t + "\": key = value";
            return false;
        }
        if (current.empty()) {
            error = where + "a setting before any [section]";
            return false;
        }
        if (!set(current, trim(t.substr(0, eq)), trim(t.substr(eq + 1)), error)) {
            error = where + error;
            return false;
        }
    }
    return true;
}

bool Config::read(const std::string& path, std::string& error) {
    std::ifstream f(path.c_str());
    if (!f) {
        *this = defaults();
        return true;
    }
    std::stringstream ss;
    ss << f.rdbuf();
    if (!parse(ss.str(), error)) {
        error = path + ": " + error;
        return false;
    }
    return true;
}

std::string Config::text() const {
    std::ostringstream o;
    o << "# AX25Net settings (every key, defaults included; ax25net keys explains them)\n";
    std::size_t nd = 0;
    const SectionDef* defs = sectionDefs(nd);
    // fixed sections first, in schema order, then the named ones as they come
    for (int pass = 0; pass < 2; ++pass)
        for (std::size_t d = 0; d < nd; ++d) {
            if (defs[d].repeated != (pass == 1)) continue;
            for (std::size_t i = 0; i < sections.size(); ++i) {
                if (sectionType(sections[i].name) != defs[d].type) continue;
                o << "\n# ---- " << defs[d].help << "\n[" << sections[i].name << "]\n";
                for (std::size_t k = 0; k < defs[d].count; ++k) {
                    const KeyDef& kd = defs[d].keys[k];
                    o << "# " << kd.help << (kd.kind == Choice ? std::string(" (") + kd.choices + ")" : std::string()) << "\n";
                    o << kd.name << " = " << get(sections[i].name, kd.name) << "\n";
                }
            }
        }
    return o.str();
}

bool Config::write(const std::string& path, std::string& error) const {
    const std::size_t slash = path.rfind('/');
    if (slash != std::string::npos && slash > 0) {
        std::string acc;
        std::vector<std::string> parts = split(path.substr(0, slash), '/');
        acc = path[0] == '/' ? "" : ".";
        for (std::size_t i = 0; i < parts.size(); ++i) {
            acc += "/" + parts[i];
            ::mkdir(acc.c_str(), 0755);
        }
    }
    std::ofstream f(path.c_str());
    if (!f) {
        error = "cannot write " + path;
        return false;
    }
    f << text();
    return true;
}

std::string configPath(const std::string& cmd) {
    if (!cmd.empty()) return cmd;
    if (const char* e = std::getenv("AX25NET_CONFIG")) return e;
    const char* home = std::getenv("HOME");
    return std::string(home ? home : ".") + "/.config/ax25net/ax25net.ini";
}

}  // namespace app
}  // namespace axn
