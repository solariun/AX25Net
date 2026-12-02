// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/irc/Message.h
//  Layer:  IRC (messages)
//
//  What this file does
//  -------------------
//  One IRC message (RFC 1459 §2.3.1, RFC 2812 §2.3): an optional
//  ":prefix", a command (word or 3-digit numeric) and up to 15
//  parameters, the last possibly ":trailing" with spaces.  parse() reads a
//  line (without CR LF; IRCv3 tags "@..." are skipped), str() writes one.
// ============================================================================
#ifndef AXN_IRC_MESSAGE_H
#define AXN_IRC_MESSAGE_H

#include <string>
#include <vector>

#include "core/Text.h"

namespace axn {
namespace irc {

struct Message {
    std::string prefix, command;
    std::vector<std::string> params;

    static bool parse(const std::string& line, Message& m) {
        m = Message();
        std::size_t i = 0;
        const std::size_t n = line.size();
        while (i < n && line[i] == ' ') ++i;
        if (i < n && line[i] == '@') {  // IRCv3 tags: ignored
            while (i < n && line[i] != ' ') ++i;
            while (i < n && line[i] == ' ') ++i;
        }
        if (i < n && line[i] == ':') {
            const std::size_t e = line.find(' ', i);
            if (e == std::string::npos) return false;
            m.prefix = line.substr(i + 1, e - i - 1);
            i = e;
            while (i < n && line[i] == ' ') ++i;
        }
        std::size_t e = line.find(' ', i);
        if (e == std::string::npos) e = n;
        m.command = upper(line.substr(i, e - i));
        if (m.command.empty()) return false;
        i = e;
        while (i < n) {
            while (i < n && line[i] == ' ') ++i;
            if (i >= n) break;
            if (line[i] == ':' || m.params.size() == 14) {
                m.params.push_back(line.substr(line[i] == ':' ? i + 1 : i));
                break;
            }
            e = line.find(' ', i);
            if (e == std::string::npos) e = n;
            m.params.push_back(line.substr(i, e - i));
            i = e;
        }
        return true;
    }

    // colonLast: the last parameter always as ":trailing" (numerics' text).
    std::string str(bool colonLast = false) const {
        std::string s;
        if (!prefix.empty()) s += ":" + prefix + " ";
        s += command;
        for (std::size_t k = 0; k < params.size(); ++k) {
            const std::string& p = params[k];
            const bool last = k + 1 == params.size();
            s += ' ';
            if (last && (colonLast || p.empty() || p[0] == ':' || p.find(' ') != std::string::npos)) s += ':';
            s += p;
        }
        return s;
    }

    const std::string& param(std::size_t k) const {
        static const std::string empty;
        return k < params.size() ? params[k] : empty;
    }
};

}  // namespace irc
}  // namespace axn

#endif
