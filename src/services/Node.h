// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/services/Node.h
//  Layer:  Services (the node prompt)
//
//  What this file does
//  -------------------
//  What a station gets when it connects to our plain callsign with a
//  packet terminal: a greeting, the list of services, and a prompt:
//      S            services (name, SSID, what it is)
//      C <service>  connect to one (the session is handed over to it)
//      I            about this station
//      B            bye
//  Lines may end with CR, LF or both; commands are not case-sensitive.
// ============================================================================
#ifndef AXN_SERVICES_NODE_H
#define AXN_SERVICES_NODE_H

#include <map>
#include <memory>
#include <string>

#include "core/Text.h"
#include "stack/Stack.h"

namespace axn {

class Node {
public:
    Node(Stack& stack, const std::string& greeting, const std::string& info);
    ~Node();
    void accept(StreamPtr s);
    int sessions() const { return static_cast<int>(sessions_.size()); }

private:
    void line(Stream* s, const std::string& l);
    void services(StreamPtr s);
    void prompt(StreamPtr s);
    Stack& stack_;
    std::string greeting_, info_;
    struct Session {
        StreamPtr stream;
        LineSplitter lines;
    };
    std::map<Stream*, std::unique_ptr<Session> > sessions_;
    std::shared_ptr<bool> alive_;
};

}  // namespace axn

#endif
