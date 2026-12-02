// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/services/Node.cpp
//  Layer:  Services (the node prompt)
//
//  What this file does
//  -------------------
//  Node.h.  Output lines end with CR (packet terminals).
// ============================================================================
#include "services/Node.h"

#include <cstdio>

#include "core/Log.h"

namespace axn {

Node::Node(Stack& stack, const std::string& greeting, const std::string& info) : stack_(stack), greeting_(greeting), info_(info), alive_(new bool(true)) {}

Node::~Node() {
    *alive_ = false;
    for (std::map<Stream*, std::unique_ptr<Session> >::iterator i = sessions_.begin(); i != sessions_.end(); ++i) {
        i->second->stream->onData = std::function<void(const std::uint8_t*, std::size_t)>();
        i->second->stream->onClose = std::function<void(const std::string&)>();
    }
}

void Node::prompt(StreamPtr s) { s->send(stack_.mycall().str() + "> "); }

void Node::services(StreamPtr s) {
    std::vector<Stack::ServiceInfo> v = stack_.services();
    std::string out = "Services:\r";
    int n = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i].name == "irc-link") continue;
        char b[160];
        std::snprintf(b, sizeof b, "  %-10s %-10s %s\r", v[i].name.c_str(), v[i].ssid >= 0 ? stack_.address(v[i].ssid).str().c_str() : "-", v[i].description.c_str());
        out += b;
        ++n;
    }
    if (!n) out += "  (none)\r";
    s->send(out);
}

void Node::accept(StreamPtr s) {
    Stream* key = s.get();
    std::unique_ptr<Session> sess(new Session);
    sess->stream = s;
    sessions_[key] = std::move(sess);
    std::shared_ptr<bool> alive = alive_;
    s->onData = [this, alive, key](const std::uint8_t* d, std::size_t n) {
        if (!*alive) return;
        std::map<Stream*, std::unique_ptr<Session> >::iterator it = sessions_.find(key);
        if (it == sessions_.end()) return;
        std::vector<std::string> got;
        it->second->lines.feed(reinterpret_cast<const char*>(d), n, [&got](const std::string& l) { got.push_back(l); });
        for (std::size_t i = 0; i < got.size(); ++i) {
            if (sessions_.find(key) == sessions_.end()) return;  // handed over or gone
            line(key, got[i]);
        }
    };
    s->onClose = [this, alive, key](const std::string&) {
        if (*alive) sessions_.erase(key);
    };
    std::string hello = greeting_.empty() ? "AX25Net node " + stack_.mycall().str() : greeting_;
    s->send(hello + "\r");
    services(s);
    s->send("Commands: S services, C <service> connect, I info, B bye\r");
    prompt(s);
}

void Node::line(Stream* key, const std::string& raw) {
    StreamPtr s = sessions_[key]->stream;
    const std::vector<std::string> w = words(trim(raw));
    if (w.empty()) {
        prompt(s);
        return;
    }
    const std::string c = upper(w[0]);
    if (c == "B" || c == "BYE" || c == "Q" || c == "QUIT") {
        s->send("73!\r");
        sessions_.erase(key);
        s->onData = std::function<void(const std::uint8_t*, std::size_t)>();
        s->onClose = std::function<void(const std::string&)>();
        s->close();
        return;
    }
    if (c == "S" || c == "SERVICES" || c == "H" || c == "HELP" || c == "?") {
        services(s);
        s->send("Commands: S services, C <service> connect, I info, B bye\r");
    } else if (c == "I" || c == "INFO") {
        s->send((info_.empty() ? std::string("AX25Net: AX.25 / TCP-IP / IRC for amateur radio") : info_) + "\r");
    } else if ((c == "C" || c == "CONNECT") && w.size() >= 2) {
        const std::string name = lower(w[1]);
        if (name != "irc-link" && name != "link" && stack_.hasService(name)) {
            s->send("*** connected to " + name + "\r");
            sessions_.erase(key);
            s->onData = std::function<void(const std::uint8_t*, std::size_t)>();
            s->onClose = std::function<void(const std::string&)>();
            log::info("node", s->remote + " -> " + name);
            stack_.open(name, s);
            return;
        }
        s->send("*** no service \"" + w[1] + "\" (S lists them)\r");
    } else {
        s->send("*** unknown command (S services, C <service>, I info, B bye)\r");
    }
    prompt(s);
}

}  // namespace axn
