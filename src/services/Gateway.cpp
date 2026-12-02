// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/services/Gateway.cpp
//  Layer:  Services (gateway: AX.25 <-> local TCP)
//
//  What this file does
//  -------------------
//  Gateway.h.
// ============================================================================
#include "services/Gateway.h"

#include "core/Log.h"
#include "core/Text.h"

namespace axn {

Gateway::Gateway(Stack& stack, PeerLinks* peers) : stack_(stack), peers_(peers), alive_(new bool(true)) {}

Gateway::~Gateway() {
    *alive_ = false;
    for (std::size_t i = 0; i < services_.size(); ++i) {
        if (services_[i].ssid >= 0) stack_.unbind(services_[i].ssid);
        if (services_[i].byName) stack_.unname(services_[i].name);
    }
    forwards_.clear();
    pipes_.clear();
}

bool Gateway::addService(const ServiceDef& d, std::string& error) {
    if (d.port <= 0) {
        error = "service " + d.name + ": no target port";
        return false;
    }
    services_.push_back(d);
    const std::size_t idx = services_.size() - 1;
    std::shared_ptr<bool> alive = alive_;
    Stack::Acceptor a = [this, alive, idx](StreamPtr s) {
        if (*alive) serve(services_[idx], s);
    };
    if (d.ssid >= 0 && !stack_.bind(d.ssid, d.name, a, error)) {
        services_.pop_back();
        return false;
    }
    if (d.byName) stack_.name(d.name, d.description.empty() ? "gateway to " + d.host + ":" + std::to_string(d.port) : d.description, a);
    return true;
}

void Gateway::serve(const ServiceDef& d, StreamPtr s) {
    s->service = d.name;
    std::string err;
    bool inProgress = false;
    int fd = tcpConnect(d.host, d.port, &inProgress, err);
    if (fd < 0) {
        log::warn("gateway", d.name + ": " + err);
        s->send("*** " + d.name + " is not available\r");
        s->close();
        return;
    }
    log::info("gateway", s->remote + " -> " + d.name + " (" + d.host + ":" + std::to_string(d.port) + ")");
    if (!d.banner.empty()) s->send(d.banner + "\r");
    std::unique_ptr<Socket> sock(new Socket(stack_.loop(), fd, inProgress));
    adopt(std::unique_ptr<Pipe>(new Pipe(stack_.loop(), std::move(sock), s, 2048, "*** " + d.name + " is not available\r")));
}

void Gateway::adopt(std::unique_ptr<Pipe> p) {
    Pipe* raw = p.get();
    std::shared_ptr<bool> alive = alive_;
    p->onDone = [this, alive, raw](const std::string& why) {
        if (!*alive) return;
        for (std::size_t i = 0; i < pipes_.size(); ++i)
            if (pipes_[i].get() == raw) {
                log::info("gateway", "session with " + raw->stream()->remote + " ended: " + why);
                pipes_.erase(pipes_.begin() + static_cast<long>(i));
                return;
            }
    };
    pipes_.push_back(std::move(p));
}

bool Gateway::addForward(const ForwardDef& d, std::string& error) {
    if (d.remote.empty() && (d.peer.empty() || d.service.empty())) {
        error = "forward " + d.name + ": needs remote, or peer and service";
        return false;
    }
    std::unique_ptr<Fwd> f(new Fwd);
    f->def = d;
    f->listener.reset(new Listener(stack_.loop()));
    if (!f->listener->listen(d.host, d.port, error)) return false;
    Fwd* raw = f.get();
    std::shared_ptr<bool> alive = alive_;
    f->listener->onAccept = [this, alive, raw](int fd) {
        if (!*alive) return;
        std::unique_ptr<Socket> sock(new Socket(stack_.loop(), fd));
        std::string err;
        StreamPtr s;
        if (!raw->def.peer.empty()) {
            s = peers_ ? peers_->open(raw->def.peer, raw->def.service, err) : StreamPtr();
            if (!peers_) err = "no peer links";
        } else {
            s = stack_.connect(raw->def.remote, raw->def.via, err);
        }
        if (!s) {
            log::warn("forward " + raw->def.name, err);
            sock->send("*** " + err + "\r\n");
            Socket* p = sock.release();
            p->close(true);
            stack_.loop().after(6000, [p]() { delete p; });
            return;
        }
        s->service = "forward " + raw->def.name;
        log::info("forward " + raw->def.name, sock->peer() + " -> " + (raw->def.peer.empty() ? raw->def.remote : raw->def.peer + "/" + raw->def.service));
        adopt(std::unique_ptr<Pipe>(new Pipe(stack_.loop(), std::move(sock), s)));
    };
    forwards_.push_back(std::move(f));
    return true;
}

int Gateway::forwardPort(const std::string& name) const {
    for (std::size_t i = 0; i < forwards_.size(); ++i)
        if (forwards_[i]->def.name == name) return forwards_[i]->listener->port();
    return -1;
}

}  // namespace axn
