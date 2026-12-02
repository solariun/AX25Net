// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/app/Config.h
//  Layer:  Program (settings)
//
//  What this file does
//  -------------------
//  Every setting: the schema (sections, keys, kinds, defaults, ranges and
//  help — the one list the INI file, `ax25net keys`, the README's reference
//  and the TUI's form are all made from) and the INI file itself
//  (~/.config/ax25net/ax25net.ini, AX25NET_CONFIG, --config):
//      [station] [host] [node] [irc] [link] [ip]      once each
//      [transport.NAME] [service.NAME] [forward.NAME] [peer.NAME]   any number
//  Reading is strict (an unknown section or key, a number out of range or
//  a word not among a choice's is an error, with its line); writing puts
//  every key, defaults included, each under its help as a comment.
//  Comments are whole lines starting with # or ; (values may contain both:
//  "#ax25", a MOTD).
// ============================================================================
#ifndef AXN_APP_CONFIG_H
#define AXN_APP_CONFIG_H

#include <map>
#include <string>
#include <vector>

namespace axn {
namespace app {

enum Kind { Text, Int, Bool, Choice };

struct KeyDef {
    const char* name;
    const char* value;    // default
    Kind kind;
    const char* choices;  // Choice: "a|b|c"
    int min, max;         // Int
    const char* help;
};

struct SectionDef {
    const char* type;     // "station", "transport" ...
    bool repeated;        // [type.NAME], any number
    const KeyDef* keys;
    std::size_t count;
    const char* help;
};

const SectionDef* sectionDefs(std::size_t& count);
const SectionDef* sectionDef(const std::string& type);
std::string sectionType(const std::string& section);  // "transport.radio" -> "transport"
std::string sectionName(const std::string& section);  // "transport.radio" -> "radio"
const KeyDef* keyDef(const std::string& section, const std::string& key);
std::vector<std::string> choicesOf(const KeyDef& k);

class Config {
public:
    struct Section {
        std::string name;
        std::map<std::string, std::string> values;
    };

    // A new station's file: the fixed sections and one KISS-over-TCP
    // transport [transport.radio] on 127.0.0.1:8001.
    static Config defaults();

    bool parse(const std::string& text, std::string& error);
    bool read(const std::string& path, std::string& error);  // a missing file: defaults()
    bool write(const std::string& path, std::string& error) const;
    std::string text() const;

    std::string get(const std::string& section, const std::string& key) const;  // default when unset
    long num(const std::string& section, const std::string& key) const;
    bool yes(const std::string& section, const std::string& key) const;
    // Checks the value against the schema; false + error.
    bool set(const std::string& section, const std::string& key, const std::string& value, std::string& error);
    // "irc.motd=Hello", "transport.radio.port=8001"
    bool assign(const std::string& dotted, std::string& error);

    bool has(const std::string& section) const;
    bool addSection(const std::string& section, std::string& error);  // [type.NAME] with defaults
    void removeSection(const std::string& section);
    std::vector<std::string> named(const std::string& type) const;    // the NAMEs of [type.NAME]
    std::vector<Section> sections;  // in file order

private:
    Section* find(const std::string& section);
    const Section* find(const std::string& section) const;
};

bool validValue(const KeyDef& k, const std::string& value, std::string& error);
std::string configPath(const std::string& commandLine);

}  // namespace app
}  // namespace axn

#endif
