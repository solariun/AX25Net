// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/services/PeerLink.cpp
//  Layer:  Services (peer-to-peer links)
//
//  What this file does
//  -------------------
//  PeerLink.h, and ChannelStream: one channel of a link as a Stream.  A
//  channel's data goes out in pieces of at most 256 bytes so channels
//  interleave on the link; its backlog is the link's.
// ============================================================================
#include "services/PeerLink.h"

#include "core/Log.h"
#include "core/Text.h"

namespace axn {

class ChannelStream : public Stream {
public:
    ChannelStream(Link* l, std::uint16_t chan, bool in) : link_(l), chan_(chan), state_(in ? Connected : Connecting) {
        kind = "link";
        via = "peer " + l->def().name;
        remote = l->def().call;
        incoming = in;
        opened = nowMs();
    }
    bool send(const std::uint8_t* d, std::size_t n) {
        if (state_ == Closed || state_ == Closing || !link_) return false;
        bytesOut += n;
        if (state_ == Connecting) {
            pending_.append(reinterpret_cast<const char*>(d), n);
            return true;
        }
        for (std::size_t off = 0; off < n; off += 256) link_->sendFrame('D', chan_, d + off, n - off < 256 ? n - off : 256);
        return true;
    }
    std::size_t backlog() const { return pending_.size() + (link_ && link_->carrier_ ? link_->carrier_->backlog() : 0); }
    void close() {
        if (state_ == Closed) return;
        if (link_) link_->sendFrame('C', chan_, std::string());
        ended("closed");
    }
    State state() const { return state_; }

    void accepted() {
        if (state_ != Connecting) return;
        state_ = Connected;
        if (!pending_.empty()) {
            std::string p;
            p.swap(pending_);
            send(reinterpret_cast<const std::uint8_t*>(p.data()), p.size());
            bytesOut -= p.size();
        }
        fireConnect();
    }
    void data(const std::uint8_t* d, std::size_t n) { fireData(d, n); }
    void ended(const std::string& why) {
        if (state_ == Closed) return;
        state_ = Closed;
        if (link_) link_->chans_.erase(chan_);
        link_ = 0;
        fireClose(why);
    }

private:
    Link* link_;
    std::uint16_t chan_;
    State state_;
    std::string pending_;
};

// ---- Link

Link::Link(PeerLinks& owner, const PeerDef& def)
    : owner_(owner), def_(def), state_(Down), initiator_(false), nextChan_(1), retryTimer_(0), alive_(new bool(true)) {}

Link::~Link() {
    *alive_ = false;
    if (retryTimer_) owner_.stack_.loop().cancel(retryTimer_);
    lost("stopped");
    if (carrier_) {
        carrier_->onData = std::function<void(const std::uint8_t*, std::size_t)>();
        carrier_->onClose = std::function<void(const std::string&)>();
        carrier_->close();
    }
}

const char* Link::stateName(State s) {
    switch (s) {
        case Down: return "down";
        case Dialing: return "dialling";
        case Hello: return "hello";
        default: return "up";
    }
}

int Link::channels() const { return static_cast<int>(chans_.size()); }

void Link::sendFrame(char type, std::uint16_t chan, const std::uint8_t* d, std::size_t n) {
    if (!carrier_) return;
    std::string f;
    f += type;
    f += static_cast<char>(chan >> 8);
    f += static_cast<char>(chan & 0xFF);
    f += static_cast<char>((n >> 8) & 0xFF);
    f += static_cast<char>(n & 0xFF);
    f.append(reinterpret_cast<const char*>(d), n);
    carrier_->send(f);
}

void Link::dial() {
    retryTimer_ = 0;
    if (!owner_.started_ || state_ != Down || !def_.dial) return;
    std::string err;
    StreamPtr s = owner_.stack_.connect(def_.call, def_.via, err, owner_.ssid_);
    if (!s) {
        log::warn("peer " + def_.name, "cannot dial " + def_.call + ": " + err);
        lost(err);
        return;
    }
    s->service = "peer " + def_.name;
    attach(s, true);
}

void Link::attach(StreamPtr carrier, bool initiator) {
    if (retryTimer_) owner_.stack_.loop().cancel(retryTimer_);
    retryTimer_ = 0;
    carrier_ = carrier;
    initiator_ = initiator;
    nextChan_ = initiator ? 1 : 2;
    rx_.clear();
    state_ = initiator ? Dialing : Hello;
    std::shared_ptr<bool> alive = alive_;
    StreamPtr c = carrier;
    carrier->onConnect = [this, alive]() {
        if (!*alive) return;
        state_ = Hello;
        sendFrame('H', 0, "AX25NET/1 " + owner_.stack_.mycall().str() + " " + def_.name);
    };
    carrier->onData = [this, alive](const std::uint8_t* d, std::size_t n) {
        if (*alive) input(d, n);
    };
    carrier->onClose = [this, alive, c](const std::string& why) {
        if (*alive && carrier_ == c) lost(why);
    };
    if (initiator && carrier->connected()) carrier->onConnect();
}

void Link::input(const std::uint8_t* d, std::size_t n) {
    rx_.append(reinterpret_cast<const char*>(d), n);
    while (rx_.size() >= 5) {
        const std::uint16_t chan = static_cast<std::uint16_t>((static_cast<unsigned char>(rx_[1]) << 8) | static_cast<unsigned char>(rx_[2]));
        const std::size_t len = (static_cast<std::size_t>(static_cast<unsigned char>(rx_[3])) << 8) | static_cast<unsigned char>(rx_[4]);
        if (rx_.size() < 5 + len) return;
        const char type = rx_[0];
        const std::string payload = rx_.substr(5, len);
        rx_.erase(0, 5 + len);
        frame(type, chan, payload);
        if (!carrier_) return;
    }
}

void Link::frame(char type, std::uint16_t chan, const std::string& payload) {
    if (type == 'H') {
        if (!startsWith(payload, "AX25NET/")) {
            log::warn("peer " + def_.name, "not an AX25Net link: closing");
            carrier_->close();
            return;
        }
        if (!initiator_) sendFrame('H', 0, "AX25NET/1 " + owner_.stack_.mycall().str() + " " + def_.name);
        if (state_ != Up) {
            state_ = Up;
            log::info("peer " + def_.name, "link up with " + def_.call + " (" + payload + ")");
            if (owner_.onUp) owner_.onUp(*this);
        }
        return;
    }
    if (state_ != Up) return;
    std::map<std::uint16_t, std::weak_ptr<ChannelStream> >::iterator it = chans_.find(chan);
    std::shared_ptr<ChannelStream> ch = it == chans_.end() ? std::shared_ptr<ChannelStream>() : it->second.lock();
    switch (type) {
        case 'O': {
            if (ch) return;  // (already open: ignore)
            if (!owner_.stack_.hasService(payload)) {
                sendFrame('R', chan, "no service \"" + payload + "\" here");
                return;
            }
            std::shared_ptr<ChannelStream> s(new ChannelStream(this, chan, true));
            s->local = owner_.stack_.mycall().str();
            chans_[chan] = s;
            owner_.stack_.track(s);
            sendFrame('A', chan, std::string());
            owner_.stack_.open(payload, s);
            return;
        }
        case 'A':
            if (ch) ch->accepted();
            return;
        case 'R':
            if (ch) ch->ended("refused: " + payload);
            return;
        case 'D':
            if (ch) ch->data(reinterpret_cast<const std::uint8_t*>(payload.data()), payload.size());
            return;
        case 'C':
            if (ch) ch->ended("closed by the other station");
            return;
        default:
            return;
    }
}

StreamPtr Link::open(const std::string& service, std::string& error) {
    if (state_ != Up) {
        error = "peer " + def_.name + " is " + stateName(state_);
        return StreamPtr();
    }
    std::uint16_t chan = nextChan_;
    nextChan_ = static_cast<std::uint16_t>(nextChan_ + 2);
    if (nextChan_ < 3) nextChan_ = initiator_ ? 1 : 2;
    std::shared_ptr<ChannelStream> s(new ChannelStream(this, chan, false));
    s->local = owner_.stack_.mycall().str();
    s->service = service;
    chans_[chan] = s;
    owner_.stack_.track(s);
    sendFrame('O', chan, service);
    return s;
}

void Link::lost(const std::string& why) {
    const bool wasUp = state_ == Up;
    state_ = Down;
    std::map<std::uint16_t, std::weak_ptr<ChannelStream> > chans;
    chans.swap(chans_);
    for (std::map<std::uint16_t, std::weak_ptr<ChannelStream> >::iterator i = chans.begin(); i != chans.end(); ++i)
        if (std::shared_ptr<ChannelStream> c = i->second.lock()) c->ended("link to " + def_.name + " lost: " + why);
    carrier_.reset();
    if (wasUp) {
        log::warn("peer " + def_.name, "link down: " + why);
        if (owner_.onDown) owner_.onDown(*this);
    }
    if (owner_.started_ && def_.dial && !retryTimer_ && why != "stopped") {
        std::shared_ptr<bool> alive = alive_;
        retryTimer_ = owner_.stack_.loop().after(def_.retry * 1000, [this, alive]() {
            if (*alive) dial();
        });
    }
}

// ---- PeerLinks

PeerLinks::PeerLinks(Stack& stack, int ssid, bool acceptUnknown) : stack_(stack), ssid_(ssid), acceptUnknown_(acceptUnknown), started_(false) {}

PeerLinks::~PeerLinks() { stop(); }

bool PeerLinks::add(const PeerDef& def, std::string& error) {
    if (def.name.empty() || def.call.empty()) {
        error = "a peer needs a name and a call";
        return false;
    }
    if (link(def.name)) {
        error = "peer " + def.name + " twice";
        return false;
    }
    links_.push_back(std::unique_ptr<Link>(new Link(*this, def)));
    return true;
}

bool PeerLinks::start(std::string& error) {
    if (!stack_.bind(ssid_, "link", [this](StreamPtr s) { incoming(s); }, error)) return false;
    started_ = true;
    for (std::size_t i = 0; i < links_.size(); ++i) {
        Link* l = links_[i].get();
        if (l->def_.dial) {
            // the first dial after the transports had a moment to come up
            std::shared_ptr<bool> alive = l->alive_;
            l->retryTimer_ = stack_.loop().after(1000 + static_cast<int>(i) * 500, [l, alive]() {
                if (*alive) l->dial();
            });
        }
    }
    return true;
}

void PeerLinks::stop() {
    if (started_) stack_.unbind(ssid_);
    started_ = false;
    links_.clear();
}

Link* PeerLinks::link(const std::string& name) {
    for (std::size_t i = 0; i < links_.size(); ++i)
        if (lower(links_[i]->def_.name) == lower(name)) return links_[i].get();
    return 0;
}

std::vector<Link*> PeerLinks::links() {
    std::vector<Link*> v;
    for (std::size_t i = 0; i < links_.size(); ++i) v.push_back(links_[i].get());
    return v;
}

StreamPtr PeerLinks::open(const std::string& peer, const std::string& service, std::string& error) {
    Link* l = link(peer);
    if (!l) {
        error = "no peer \"" + peer + "\"";
        return StreamPtr();
    }
    return l->open(service, error);
}

void PeerLinks::incoming(StreamPtr s) {
    const ax25::Addr from = ax25::Addr::make(s->remote);
    Link* match = 0;
    for (std::size_t i = 0; i < links_.size() && !match; ++i) {
        const ax25::Addr c = ax25::Addr::make(links_[i]->def_.call);
        if (std::string(c.call) == from.call) match = links_[i].get();
    }
    if (!match && acceptUnknown_) {
        PeerDef d;
        d.name = from.str();
        d.call = from.str();
        d.dial = false;
        links_.push_back(std::unique_ptr<Link>(new Link(*this, d)));
        match = links_.back().get();
    }
    if (!match) {
        log::warn("link", "refused a link from " + s->remote + " (not a configured peer)");
        s->close();
        return;
    }
    if (match->state_ == Link::Up || match->state_ == Link::Hello) {
        log::warn("peer " + match->def_.name, "already linked: refusing a second link from " + s->remote);
        s->close();
        return;
    }
    // (our own dial, if any, gives way)
    if (match->carrier_) {
        StreamPtr old = match->carrier_;
        old->onClose = std::function<void(const std::string&)>();
        old->onData = std::function<void(const std::uint8_t*, std::size_t)>();
        old->onConnect = std::function<void()>();
        old->close();
    }
    s->service = "peer " + match->def_.name;
    match->attach(s, false);
}

}  // namespace axn
