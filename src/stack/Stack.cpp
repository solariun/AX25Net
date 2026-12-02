// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/stack/Stack.cpp
//  Layer:  Stack
//
//  What this file does
//  -------------------
//  Stack.h.
// ============================================================================
#include "stack/Stack.h"

#include "core/Log.h"
#include "core/Text.h"

namespace axn {

Stack::Stack(Loop& loop) : loop_(loop), nextHandler_(1) {
    mycall_ = ax25::Addr::make("N0CALL");
    sweepTimer_ = loop_.every(5000, [this]() { sweep(); });
}

Stack::~Stack() {
    loop_.cancel(sweepTimer_);
    stopAll();
    transports_.clear();
}

void Stack::setCallsign(const std::string& call) {
    mycall_ = ax25::Addr::make(trim(call));
    updateLocals();
}

ax25::Addr Stack::address(int ssid) const {
    ax25::Addr a = mycall_;
    a.ssid = ssid & 15;
    return a;
}

void Stack::updateLocals() {
    std::vector<ax25::Addr> aliases;
    for (std::map<int, Bound>::const_iterator b = bound_.begin(); b != bound_.end(); ++b) {
        ax25::Addr a = address(b->first);
        if (!(a == mycall_)) aliases.push_back(a);
    }
    for (std::size_t i = 0; i < transports_.size(); ++i) transports_[i]->setLocals(mycall_, aliases);
}

void Stack::addTransport(std::unique_ptr<Transport> t) {
    Transport* raw = t.get();
    raw->onIncoming = [this, raw](StreamPtr s) { incoming(*raw, s); };
    raw->onUi = [this, raw](const ax25::Frame& f) {
        std::map<int, std::function<void(Transport&, const ax25::Frame&)> > h = uiHandlers_;
        for (std::map<int, std::function<void(Transport&, const ax25::Frame&)> >::iterator i = h.begin(); i != h.end(); ++i) i->second(*raw, f);
    };
    raw->onMonitor = [this, raw](const std::string& line, bool tx) {
        std::map<int, std::function<void(Transport&, const std::string&, bool)> > h = monHandlers_;
        for (std::map<int, std::function<void(Transport&, const std::string&, bool)> >::iterator i = h.begin(); i != h.end(); ++i) i->second(*raw, line, tx);
    };
    transports_.push_back(std::move(t));
    updateLocals();
    raw->start();
}

void Stack::removeTransport(const std::string& name) {
    for (std::size_t i = 0; i < transports_.size(); ++i)
        if (transports_[i]->name() == name) {
            transports_[i]->stop();
            transports_.erase(transports_.begin() + static_cast<long>(i));
            return;
        }
}

Transport* Stack::transport(const std::string& name) {
    for (std::size_t i = 0; i < transports_.size(); ++i)
        if (transports_[i]->name() == name) return transports_[i].get();
    return 0;
}

std::vector<Transport*> Stack::transports() {
    std::vector<Transport*> v;
    for (std::size_t i = 0; i < transports_.size(); ++i) v.push_back(transports_[i].get());
    return v;
}

void Stack::stopAll() {
    for (std::size_t i = 0; i < transports_.size(); ++i) transports_[i]->stop();
}

bool Stack::bind(int ssid, const std::string& service, Acceptor acceptor, std::string& error) {
    if (ssid < 0 || ssid > 15) {
        error = "SSID " + std::to_string(ssid) + " is not 0-15";
        return false;
    }
    std::map<int, Bound>::iterator b = bound_.find(ssid);
    if (b != bound_.end()) {
        error = address(ssid).str() + " is already " + b->second.service;
        return false;
    }
    Bound x = {service, acceptor};
    bound_[ssid] = x;
    updateLocals();
    return true;
}

void Stack::unbind(int ssid) {
    bound_.erase(ssid);
    updateLocals();
}

void Stack::name(const std::string& service, const std::string& description, Acceptor acceptor) {
    Named n = {description, acceptor};
    named_[lower(service)] = n;
}

void Stack::unname(const std::string& service) { named_.erase(lower(service)); }

bool Stack::open(const std::string& service, StreamPtr s) {
    std::map<std::string, Named>::iterator n = named_.find(lower(service));
    if (n == named_.end()) return false;
    s->service = lower(service);
    Acceptor a = n->second.acceptor;
    a(s);
    return true;
}

bool Stack::hasService(const std::string& service) const { return named_.count(lower(service)) > 0; }

std::vector<Stack::ServiceInfo> Stack::services() const {
    std::vector<ServiceInfo> v;
    for (std::map<std::string, Named>::const_iterator n = named_.begin(); n != named_.end(); ++n) {
        ServiceInfo i = {n->first, n->second.description, -1};
        for (std::map<int, Bound>::const_iterator b = bound_.begin(); b != bound_.end(); ++b)
            if (lower(b->second.service) == n->first) i.ssid = b->first;
        v.push_back(i);
    }
    return v;
}

void Stack::incoming(Transport& t, StreamPtr s) {
    sessions_.push_back(s);
    const ax25::Addr local = ax25::Addr::make(s->local);
    // the SSID called picks the service (our callsign, other SSIDs)
    std::map<int, Bound>::iterator b = local.call == std::string(mycall_.call) ? bound_.find(local.ssid) : bound_.end();
    if (b != bound_.end()) {
        s->service = b->second.service;
        Acceptor a = b->second.acceptor;
        a(s);
        return;
    }
    if (default_ && local == mycall_) {
        s->service = "node";
        Acceptor a = default_;
        a(s);
        return;
    }
    log::warn(t.name(), "no service on " + s->local + ": closing the session from " + s->remote);
    s->send("No service here.\r");
    s->close();
}

StreamPtr Stack::connect(const std::string& remote, const std::string& via, std::string& error, int fromSsid) {
    const std::string r = upper(trim(remote));
    if (r.empty() || r.size() > 9) {
        error = "bad callsign \"" + remote + "\"";
        return StreamPtr();
    }
    Transport* t = 0;
    if (!via.empty()) {
        t = transport(via);
        if (!t) {
            error = "no transport \"" + via + "\"";
            return StreamPtr();
        }
    } else {
        for (std::size_t i = 0; i < transports_.size() && !t; ++i)
            if (transports_[i]->up()) t = transports_[i].get();
        if (!t) {
            error = "no transport is up";
            return StreamPtr();
        }
    }
    StreamPtr s = t->connect(ax25::Addr::make(r), address(fromSsid), error);
    if (s) sessions_.push_back(s);
    return s;
}

void Stack::track(StreamPtr s) {
    if (s) sessions_.push_back(s);
}

std::vector<StreamPtr> Stack::sessions() {
    sweep();
    return sessions_;
}

void Stack::sweep() {
    const Ms now = nowMs();
    for (std::size_t i = 0; i < sessions_.size();) {
        StreamPtr& s = sessions_[i];
        // closed ones stay listed for a minute
        if (s->closed()) {
            if (!s->closedAt) s->closedAt = now;
            else if (now - s->closedAt > 60000) {
                sessions_.erase(sessions_.begin() + static_cast<long>(i));
                continue;
            }
        }
        ++i;
    }
}

bool Stack::sendUi(const std::string& via, const std::string& dest, std::uint8_t pid, const std::vector<std::uint8_t>& info, std::string& error) {
    bool any = false;
    for (std::size_t i = 0; i < transports_.size(); ++i) {
        Transport* t = transports_[i].get();
        if ((via.empty() || via == "*" ? (t->canUi() && t->up()) : t->name() == via)) {
            if (!t->sendUi(ax25::Addr::make(dest), pid, info, error)) return false;
            any = true;
        }
    }
    if (!any && error.empty()) error = via.empty() || via == "*" ? "no KISS transport is up" : "no transport \"" + via + "\"";
    return any;
}

int Stack::onUi(std::function<void(Transport&, const ax25::Frame&)> f) {
    uiHandlers_[nextHandler_] = f;
    return nextHandler_++;
}

int Stack::onMonitor(std::function<void(Transport&, const std::string&, bool)> f) {
    monHandlers_[nextHandler_] = f;
    return nextHandler_++;
}

void Stack::removeHandler(int id) {
    uiHandlers_.erase(id);
    monHandlers_.erase(id);
}

}  // namespace axn
