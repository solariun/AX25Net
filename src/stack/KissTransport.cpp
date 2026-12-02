// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/stack/KissTransport.cpp
//  Layer:  Stack (KISS transports)
//
//  What this file does
//  -------------------
//  KissTransport.h, and Ax25Stream: a Stream over an ax25::Connection.
//  AX25Toolkit's connections call back from inside their own frame
//  handling, so a connection is never deleted there: it is "retired" and
//  deleted on the next tick (a closing one after its DISC is answered).
//  Callbacks reach the stream through a holder the stream clears when it
//  goes, so a late frame never reaches a stream that is gone.
// ============================================================================
#include "stack/KissTransport.h"

#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <map>

#include "core/Log.h"
#include "core/Net.h"

namespace axn {

// ---- in-memory channels: every frame one member sends reaches the others

struct KissTransport::MemChannel {
    std::vector<KissTransport*> members;
};

namespace {
std::map<std::string, KissTransport::MemChannel*>& channels() {
    static std::map<std::string, KissTransport::MemChannel*> m;
    return m;
}
}  // namespace

// ---- Ax25Stream

class Ax25Stream : public Stream {
public:
    typedef std::shared_ptr<Ax25Stream*> Holder;

    Ax25Stream(KissTransport* t, ax25::Connection* c, bool in) : t_(t), c_(c), state_(Connecting), closeWanted_(false), holder_(new Ax25Stream*(this)) {
        kind = "ax25";
        via = t->name();
        remote = c->remote().str();
        local = c->local().str();
        incoming = in;
        opened = nowMs();
        Holder h = holder_;
        c->on_connect = [h]() {
            if (Ax25Stream* s = *h) s->connectedNow();
        };
        c->on_data = [h](const std::uint8_t* d, std::size_t n) {
            if (Ax25Stream* s = *h) s->fireData(d, n);
        };
        c->on_disconnect = [h]() {
            if (Ax25Stream* s = *h) s->lost();
        };
    }

    ~Ax25Stream() {
        *holder_ = 0;
        if (c_ && t_) t_->retire(c_, true);
    }

    bool send(const std::uint8_t* d, std::size_t n) {
        if (state_ == Closed || state_ == Closing) return false;
        bytesOut += n;
        if (state_ == Connected && c_ && c_->connected()) return c_->send(d, n);
        pending_.append(reinterpret_cast<const char*>(d), n);
        return true;
    }

    std::size_t backlog() const { return pending_.size() + (c_ ? c_->queued_bytes() : 0); }

    void close() {
        if (state_ == Closed || state_ == Closing) return;
        if (!c_) {
            state_ = Closed;
            fireClose("closed");
            return;
        }
        state_ = Closing;
        closeWanted_ = true;  // (the tick disconnects once the data is acknowledged)
        if (c_->state() == ax25::Connection::State::CONNECTING) {
            closeWanted_ = false;
            c_->disconnect();
        }
    }

    State state() const { return state_; }

    // From the transport's tick.
    void tick() {
        if (!closeWanted_ || !c_) return;
        if (c_->connected() && (backlog() > 0)) return;
        closeWanted_ = false;
        c_->disconnect();
    }

    // The transport is going away: the connection with it.
    void detach(const std::string& why) {
        if (!c_) return;
        *holder_ = 0;
        holder_.reset(new Ax25Stream*(this));
        ax25::Connection* c = c_;
        c_ = 0;
        t_->retire(c, false);
        t_ = 0;
        if (state_ != Closed) {
            state_ = Closed;
            fireClose(why);
        }
    }

private:
    void connectedNow() {
        if (state_ == Connecting) state_ = Connected;  // (closed before the UA: stays Closing)
        if (!pending_.empty() && c_) {
            std::string p;
            p.swap(pending_);
            c_->send(reinterpret_cast<const std::uint8_t*>(p.data()), p.size());
        }
        fireConnect();
    }

    void lost() {
        const State was = state_;
        state_ = Closed;
        ax25::Connection* c = c_;
        c_ = 0;
        if (t_ && c) t_->retire(c, false);
        fireClose(was == Connecting ? "no answer (or refused)" : was == Closing ? "closed" : "disconnected by the other station or link failed");
    }

    KissTransport* t_;
    ax25::Connection* c_;
    State state_;
    bool closeWanted_;
    std::string pending_;
    Holder holder_;
    friend class KissTransport;
};

// ---- KissTransport

KissTransport::KissTransport(Loop& loop, const std::string& name, const KissParams& p)
    : Transport(name), loop_(loop), p_(p), started_(false), up_(false), status_("stopped"), fd_(-1), ioWatch_(0), tickTimer_(0), retryTimer_(0),
      connecting_(false), mem_(0), alive_(new bool(true)), lossState_(12345) {
    mycall_ = ax25::Addr::make("N0CALL");
    kiss_.on_tx = [this](const std::vector<std::uint8_t>& f) {
        ++stats_.framesOut;
        stats_.bytesOut += f.size();
        if (onMonitor) {
            ax25::Frame fr;
            if (ax25::Frame::decode(f, fr)) onMonitor(fr.format(), true);
        }
    };
}

KissTransport::~KissTransport() {
    stop();
    *alive_ = false;
}

std::string KissTransport::type() const {
    return p_.mode == KissParams::Tcp ? "kiss-tcp" : p_.mode == KissParams::Serial ? "kiss-serial" : "kiss-mem";
}

std::string KissTransport::endpoint() const {
    if (p_.mode == KissParams::Tcp) return p_.host + ":" + std::to_string(p_.port);
    if (p_.mode == KissParams::Serial) return p_.device + "@" + std::to_string(p_.baud);
    return "channel " + p_.channel;
}

ax25::Config KissTransport::routerConfig() const {
    ax25::Config c;
    c.mycall = mycall_;
    c.digis = p_.digis;
    c.mtu = p_.mtu;
    c.window = p_.window < 1 ? 1 : p_.window > 7 ? 7 : p_.window;
    c.t1_ms = p_.t1;
    c.t2_ms = p_.t2;
    c.t3_ms = p_.t3;
    c.n2 = p_.n2;
    c.baud = p_.linkBaud;
    c.txdelay = p_.txdelay / 10;
    c.persist = p_.persist;
    return c;
}

void KissTransport::setLocals(const ax25::Addr& mycall, const std::vector<ax25::Addr>& aliases) {
    mycall_ = mycall;
    if (router_) {
        router_->config().mycall = mycall;
        std::vector<ax25::Addr> old = router_->aliases();
        for (std::size_t i = 0; i < old.size(); ++i) router_->remove_local(old[i]);
        for (std::size_t i = 0; i < aliases.size(); ++i) router_->add_local(aliases[i]);
    }
    aliases_ = aliases;
}

void KissTransport::start() {
    if (started_) return;
    started_ = true;
    std::shared_ptr<bool> alive = alive_;
    tickTimer_ = loop_.every(20, [this, alive]() {
        if (*alive) pollRouter();
    });
    open();
}

void KissTransport::stop() {
    if (!started_) return;
    started_ = false;
    if (tickTimer_) loop_.cancel(tickTimer_);
    if (retryTimer_) loop_.cancel(retryTimer_);
    tickTimer_ = retryTimer_ = 0;
    down("stopped");
    status_ = "stopped";
}

void KissTransport::open() {
    retryTimer_ = 0;
    if (!started_ || up_) return;
    std::string err;
    if (p_.mode == KissParams::Memory) {
        MemChannel*& ch = channels()[p_.channel];
        if (!ch) ch = new MemChannel;
        ch->members.push_back(this);
        mem_ = ch;
        std::shared_ptr<bool> alive = alive_;
        kiss_.on_send_hook = [this, alive](const std::vector<std::uint8_t>& f) {
            if (!mem_) return false;
            // the channel loses some frames when asked (tests of retries)
            if (p_.loss > 0) {
                lossState_ = lossState_ * 1103515245u + 12345u;
                if (((lossState_ >> 8) % 10000u) < static_cast<unsigned>(p_.loss * 10000)) return true;
            }
            for (std::size_t i = 0; i < mem_->members.size(); ++i) {
                KissTransport* m = mem_->members[i];
                if (m == this) continue;
                std::shared_ptr<bool> ma = m->alive_;
                m->loop_.post([m, ma, f]() {
                    if (*ma) m->memDeliver(f);
                });
            }
            return true;
        };
        opened();
        return;
    }
    if (p_.mode == KissParams::Serial) {
        if (!kiss_.open(p_.device, p_.baud)) {
            down(std::string("cannot open ") + p_.device + ": " + std::strerror(errno));
            return;
        }
        fd_ = kiss_.fd();
        opened();
        return;
    }
    // TCP: connect without blocking
    bool inProgress = false;
    fd_ = tcpConnect(p_.host, p_.port, &inProgress, err);
    if (fd_ < 0) {
        down(err);
        return;
    }
    status_ = "connecting";
    connecting_ = true;
    std::shared_ptr<bool> alive = alive_;
    ioWatch_ = loop_.watch(fd_, POLLOUT, [this, alive](short ev) {
        if (!*alive || !connecting_) return;
        int e = 0;
        socklen_t len = sizeof e;
        ::getsockopt(fd_, SOL_SOCKET, SO_ERROR, &e, &len);
        loop_.unwatch(ioWatch_);
        ioWatch_ = 0;
        connecting_ = false;
        if (e != 0 || (ev & (POLLERR | POLLNVAL))) {
            ::close(fd_);
            fd_ = -1;
            down(std::string("connect ") + endpoint() + ": " + std::strerror(e ? e : ECONNREFUSED));
            return;
        }
        kiss_.open_fd(fd_);
        opened();
    });
    if (!inProgress) {
        // connected at once (loopback): the watch fires on the next round anyway
    }
}

void KissTransport::opened() {
    router_.reset(new ax25::Router(kiss_, routerConfig()));
    for (std::size_t i = 0; i < aliases_.size(); ++i) router_->add_local(aliases_[i]);
    if (p_.mode != KissParams::Memory) {
        kiss_.set_port(p_.kissPort);
        kiss_.set_txdelay(p_.txdelay);
        kiss_.set_persistence(p_.persist);
        kiss_.set_slottime(p_.slottime);
    }
    router_->on_monitor = [this](const ax25::Frame& f) {
        ++stats_.framesIn;
        stats_.bytesIn += f.info.size() + 16;
        if (onMonitor) onMonitor(f.format(), false);
    };
    router_->on_ui = [this](const ax25::Frame& f) {
        if (onUi) onUi(f);
    };
    router_->listen([this](ax25::Connection* c) {
        std::shared_ptr<Ax25Stream> s(new Ax25Stream(this, c, true));
        streams_.push_back(s);
        log::info(name_, "incoming session " + s->remote + " -> " + s->local);
        if (onIncoming) onIncoming(s);
        else s->close();
    });
    if (fd_ >= 0) {
        std::shared_ptr<bool> alive = alive_;
        ioWatch_ = loop_.watch(fd_, POLLIN, [this, alive](short) {
            if (*alive) pollRouter();
        });
    }
    up_ = true;
    status_ = "up";
    log::info(name_, type() + " " + endpoint() + " up as " + mycall_.str());
}

void KissTransport::memDeliver(const std::vector<std::uint8_t>& frame) {
    if (router_ && up_) kiss_.test_inject(frame);
}

void KissTransport::pollRouter() {
    reapRetired();
    if (!router_) return;
    router_->poll();
    for (std::size_t i = 0; i < streams_.size();) {
        std::shared_ptr<Ax25Stream> s = streams_[i].lock();
        if (!s || s->state() == Stream::Closed) {
            streams_.erase(streams_.begin() + static_cast<long>(i));
            continue;
        }
        s->tick();
        ++i;
    }
    if (ioWatch_) loop_.setEvents(ioWatch_, static_cast<short>(POLLIN | (kiss_.tx_pending() ? POLLOUT : 0)));
    if (kiss_.eof()) down("the TNC closed the connection");
}

void KissTransport::retire(ax25::Connection* c, bool graceful) {
    if (!c) return;
    Retired r = {c, 0};
    if (graceful && c->state() != ax25::Connection::State::DISCONNECTED) {
        c->disconnect();
        r.until = nowMs() + static_cast<Ms>(p_.t1) * static_cast<Ms>(p_.n2 + 1);
    }
    c->on_connect = std::function<void()>();
    c->on_data = std::function<void(const std::uint8_t*, std::size_t)>();
    retired_.push_back(r);
}

void KissTransport::reapRetired() {
    const Ms now = nowMs();
    for (std::size_t i = 0; i < retired_.size();) {
        ax25::Connection* c = retired_[i].conn;
        if (c->state() == ax25::Connection::State::DISCONNECTED || now >= retired_[i].until) {
            retired_.erase(retired_.begin() + static_cast<long>(i));
            delete c;
            continue;
        }
        ++i;
    }
}

void KissTransport::down(const std::string& why) {
    const bool was = up_;
    up_ = false;
    std::vector<std::weak_ptr<Ax25Stream> > live;
    live.swap(streams_);
    for (std::size_t i = 0; i < live.size(); ++i)
        if (std::shared_ptr<Ax25Stream> s = live[i].lock()) s->detach("transport " + name_ + " down: " + why);
    for (std::size_t i = 0; i < retired_.size(); ++i) delete retired_[i].conn;
    retired_.clear();
    router_.reset();
    if (ioWatch_) loop_.unwatch(ioWatch_);
    ioWatch_ = 0;
    if (connecting_ && fd_ >= 0) ::close(fd_);
    connecting_ = false;
    kiss_.close();
    fd_ = -1;
    if (mem_) {
        for (std::size_t i = 0; i < mem_->members.size(); ++i)
            if (mem_->members[i] == this) {
                mem_->members.erase(mem_->members.begin() + static_cast<long>(i));
                break;
            }
        mem_ = 0;
        kiss_.on_send_hook = std::function<bool(const std::vector<std::uint8_t>&)>();
    }
    status_ = "down: " + why;
    if (was || why != "stopped") log::warn(name_, status_);
    scheduleRetry();
}

void KissTransport::scheduleRetry() {
    if (!started_ || retryTimer_) return;
    std::shared_ptr<bool> alive = alive_;
    retryTimer_ = loop_.after(p_.retry * 1000, [this, alive]() {
        if (*alive) open();
    });
}

StreamPtr KissTransport::connect(const ax25::Addr& remote, const ax25::Addr& local, std::string& error) {
    if (!up_ || !router_) {
        error = name_ + " is " + status_;
        return StreamPtr();
    }
    ax25::Connection* c = router_->connect(remote, local.empty() ? mycall_ : local);
    std::shared_ptr<Ax25Stream> s(new Ax25Stream(this, c, false));
    streams_.push_back(s);
    return s;
}

bool KissTransport::sendUi(const ax25::Addr& dest, std::uint8_t pid, const std::vector<std::uint8_t>& info, std::string& error) {
    if (!up_ || !router_) {
        error = name_ + " is " + status_;
        return false;
    }
    router_->send_ui(dest, pid, info.empty() ? 0 : &info[0], info.size());
    return true;
}

int KissTransport::sessions() const {
    int n = 0;
    for (std::size_t i = 0; i < streams_.size(); ++i) {
        std::shared_ptr<Ax25Stream> s = streams_[i].lock();
        if (s && s->state() != Stream::Closed) ++n;
    }
    return n;
}

}  // namespace axn
