// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/stack/KissHub.cpp
//  Layer:  Stack (a pretend radio channel)
//
//  What this file does
//  -------------------
//  KissHub.h.
// ============================================================================
#include "stack/KissHub.h"

#include "core/Log.h"

namespace axn {

KissHub::KissHub(Loop& loop) : loop_(loop), listener_(loop), frames_(0), alive_(new bool(true)) {}

KissHub::~KissHub() { *alive_ = false; }

bool KissHub::listen(const std::string& host, int port, std::string& error) {
    if (!listener_.listen(host, port, error)) return false;
    std::shared_ptr<bool> alive = alive_;
    listener_.onAccept = [this, alive](int fd) {
        if (!*alive) return;
        std::unique_ptr<Client> c(new Client);
        c->socket.reset(new Socket(loop_, fd));
        Client* key = c.get();
        c->socket->onData = [this, alive, key](const char* d, std::size_t n) {
            if (!*alive) return;
            std::vector<ax25::kiss::Frame> fs = key->decoder.feed(reinterpret_cast<const std::uint8_t*>(d), n);
            for (std::size_t i = 0; i < fs.size(); ++i) {
                if (fs[i].command != ax25::kiss::Cmd::Data) continue;
                ++frames_;
                const std::vector<std::uint8_t> out = ax25::kiss::encode(fs[i].data, ax25::kiss::Cmd::Data, fs[i].port);
                for (std::map<Client*, std::unique_ptr<Client> >::iterator o = clients_.begin(); o != clients_.end(); ++o)
                    if (o->first != key) o->second->socket->send(&out[0], out.size());
            }
        };
        c->socket->onClose = [this, alive, key](const std::string&) {
            if (*alive) loop_.post([this, alive, key]() {
                if (*alive) clients_.erase(key);
            });
        };
        log::info("hub", "client " + c->socket->peer());
        clients_[key] = std::move(c);
    };
    log::info("hub", "KISS hub on " + listener_.address());
    return true;
}

}  // namespace axn
