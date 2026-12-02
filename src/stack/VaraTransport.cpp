// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/stack/VaraTransport.cpp
//  Layer:  Stack (VARA)
//
//  What this file does
//  -------------------
//  VaraTransport.h, and VaraStream: the one connection VARA carries.
// ============================================================================
#include "stack/VaraTransport.h"

#include <unistd.h>

#include "core/Log.h"

namespace axn {

class VaraStream : public Stream {
public:
    VaraStream(VaraTransport* t, bool in) : t_(t), state_(Connecting) {
        kind = "vara";
        via = t->name();
        incoming = in;
        opened = nowMs();
    }
    bool send(const std::uint8_t* d, std::size_t n) {
        if (state_ == Closed || state_ == Closing || !t_) return false;
        bytesOut += n;
        if (state_ == Connected) t_->streamSend(d, n);
        else pending_.append(reinterpret_cast<const char*>(d), n);
        return true;
    }
    std::size_t backlog() const { return pending_.size() + (t_ ? t_->buffer_ + (t_->data_ ? t_->data_->pending() : 0) : 0); }
    void close() {
        if (state_ == Closed || state_ == Closing) return;
        state_ = Closing;
        if (t_) t_->streamClose();
    }
    State state() const { return state_; }

    void connectedNow() {
        state_ = Connected;
        if (!pending_.empty() && t_) {
            std::string p;
            p.swap(pending_);
            t_->streamSend(reinterpret_cast<const std::uint8_t*>(p.data()), p.size());
        }
        fireConnect();
    }
    void data(const std::uint8_t* d, std::size_t n) { fireData(d, n); }
    void ended(const std::string& why) {
        if (state_ == Closed) return;
        const State was = state_;
        state_ = Closed;
        t_ = 0;
        fireClose(was == Connecting ? "no answer: " + why : why);
    }

private:
    VaraTransport* t_;
    State state_;
    std::string pending_;
};

VaraTransport::VaraTransport(Loop& loop, const std::string& name, const VaraParams& p)
    : Transport(name), loop_(loop), p_(p), started_(false), up_(false), busy_(false), ptt_(false), status_("stopped"), retryTimer_(0), connectTimer_(0),
      abortTimer_(0), buffer_(0), alive_(new bool(true)) {
    mycall_ = ax25::Addr::make("N0CALL");
}

VaraTransport::~VaraTransport() {
    stop();
    *alive_ = false;
}

std::string VaraTransport::endpoint() const {
    return p_.host + ":" + std::to_string(p_.port) + "/" + std::to_string(p_.dataPort ? p_.dataPort : p_.port + 1);
}

std::string VaraTransport::status() const {
    if (!up_) return status_;
    std::string s = "up";
    if (current_) s += current_->connected() ? ", connected to " + current_->remote : ", calling " + current_->remote;
    if (busy_) s += ", busy";
    if (ptt_) s += ", PTT";
    return s;
}

void VaraTransport::setLocals(const ax25::Addr& mycall, const std::vector<ax25::Addr>& aliases) {
    mycall_ = mycall;
    aliases_ = aliases;
    if (up_) sendMycall();
}

bool VaraTransport::isLocal(const std::string& call) const {
    const ax25::Addr a = ax25::Addr::make(call);
    if (a == mycall_) return true;
    for (std::size_t i = 0; i < aliases_.size(); ++i)
        if (aliases_[i] == a) return true;
    return false;
}

void VaraTransport::start() {
    if (started_) return;
    started_ = true;
    open();
}

void VaraTransport::stop() {
    if (!started_) return;
    started_ = false;
    if (retryTimer_) loop_.cancel(retryTimer_);
    retryTimer_ = 0;
    if (current_ && up_) command("DISCONNECT");
    down("stopped");
    status_ = "stopped";
}

void VaraTransport::command(const std::string& line) {
    if (cmd_) cmd_->send(line + "\r");
    log::debug(name_, "> " + line);
}

void VaraTransport::sendMycall() {
    std::string calls = mycall_.str();
    for (std::size_t i = 0; i < aliases_.size(); ++i) calls += " " + aliases_[i].str();
    command("MYCALL " + calls);
}

void VaraTransport::open() {
    retryTimer_ = 0;
    if (!started_ || up_) return;
    std::string err;
    bool inProgress = false;
    int fc = tcpConnect(p_.host, p_.port, &inProgress, err);
    if (fc < 0) {
        down(err);
        return;
    }
    int fd = tcpConnect(p_.host, p_.dataPort ? p_.dataPort : p_.port + 1, &inProgress, err);
    if (fd < 0) {
        ::close(fc);
        down(err);
        return;
    }
    status_ = "connecting";
    lines_.clear();
    cmd_.reset(new Socket(loop_, fc, true));
    data_.reset(new Socket(loop_, fd, true));
    std::shared_ptr<bool> alive = alive_;
    std::shared_ptr<int> ready(new int(0));
    std::function<void()> both = [this, alive, ready]() {
        if (!*alive || ++*ready < 2) return;
        up_ = true;
        status_ = "up";
        sendMycall();
        if (!p_.bandwidth.empty()) command("BW" + p_.bandwidth);
        for (std::size_t i = 0; i < p_.init.size(); ++i) command(p_.init[i]);
        command(p_.listen ? "LISTEN ON" : "LISTEN OFF");
        log::info(name_, "VARA " + endpoint() + " up as " + mycall_.str());
    };
    cmd_->onConnect = both;
    data_->onConnect = both;
    cmd_->onData = [this, alive](const char* d, std::size_t n) {
        if (!*alive) return;
        lines_.feed(d, n, [this](const std::string& l) {
            const std::string t = trim(l);
            if (!t.empty()) onLine(t);
        });
    };
    data_->onData = [this, alive](const char* d, std::size_t n) {
        if (!*alive) return;
        stats_.bytesIn += n;
        if (current_ && current_->connected()) current_->data(reinterpret_cast<const std::uint8_t*>(d), n);
    };
    cmd_->onClose = [this, alive](const std::string& why) {
        if (*alive) loop_.post([this, alive, why]() {
            if (*alive) down("command port: " + why);
        });
    };
    data_->onClose = [this, alive](const std::string& why) {
        if (*alive) loop_.post([this, alive, why]() {
            if (*alive) down("data port: " + why);
        });
    };
}

void VaraTransport::down(const std::string& why) {
    const bool was = up_;
    up_ = false;
    busy_ = ptt_ = false;
    buffer_ = 0;
    if (connectTimer_) loop_.cancel(connectTimer_);
    if (abortTimer_) loop_.cancel(abortTimer_);
    connectTimer_ = abortTimer_ = 0;
    std::shared_ptr<VaraStream> s;
    s.swap(current_);
    if (s) s->ended("transport " + name_ + " down: " + why);
    if (cmd_) cmd_->onClose = std::function<void(const std::string&)>();
    if (data_) data_->onClose = std::function<void(const std::string&)>();
    cmd_.reset();
    data_.reset();
    status_ = "down: " + why;
    if (was || why != "stopped") log::warn(name_, status_);
    if (started_ && !retryTimer_) {
        std::shared_ptr<bool> alive = alive_;
        retryTimer_ = loop_.after(p_.retry * 1000, [this, alive]() {
            if (*alive) open();
        });
    }
}

void VaraTransport::onLine(const std::string& line) {
    log::debug(name_, "< " + line);
    const std::vector<std::string> w = words(line);
    const std::string c = upper(w[0]);
    if (c == "CONNECTED" && w.size() >= 3) {
        if (connectTimer_) loop_.cancel(connectTimer_);
        connectTimer_ = 0;
        if (current_ && !current_->incoming && current_->state() == Stream::Connecting) {
            ++stats_.framesIn;
            current_->connectedNow();
            log::info(name_, "connected to " + current_->remote);
            return;
        }
        // called by another station: CONNECTED <theirs> <ours> [bw]
        std::string them = w[1], us = w[2];
        if (isLocal(them) && !isLocal(us)) std::swap(them, us);
        if (current_) current_->ended("replaced by a new connection");
        std::shared_ptr<VaraStream> s(new VaraStream(this, true));
        s->remote = ax25::Addr::make(them).str();
        s->local = ax25::Addr::make(us).str();
        current_ = s;
        ++stats_.framesIn;
        log::info(name_, "incoming connection " + s->remote + " -> " + s->local);
        if (onIncoming) onIncoming(s);
        if (current_ == s && s->state() == Stream::Connecting) s->connectedNow();
        else if (s->state() == Stream::Connecting) s->close();
        return;
    }
    if (c == "DISCONNECTED") {
        if (abortTimer_) loop_.cancel(abortTimer_);
        if (connectTimer_) loop_.cancel(connectTimer_);
        abortTimer_ = connectTimer_ = 0;
        buffer_ = 0;
        std::shared_ptr<VaraStream> s;
        s.swap(current_);
        if (s) {
            log::info(name_, "disconnected from " + s->remote);
            s->ended(s->state() == Stream::Closing ? "closed" : "disconnected");
        }
        return;
    }
    if (c == "BUFFER" && w.size() >= 2) {
        long n = 0;
        if (toInt(w[1], n) && n >= 0) buffer_ = static_cast<std::size_t>(n);
        return;
    }
    if (c == "BUSY" && w.size() >= 2) {
        busy_ = upper(w[1]) == "ON";
        return;
    }
    if (c == "PTT" && w.size() >= 2) {
        ptt_ = upper(w[1]) == "ON";
        if (ptt_) ++stats_.framesOut;
        return;
    }
    if (c == "WRONG") {
        log::warn(name_, "VARA refused a command");
        return;
    }
    if (onMonitor) onMonitor(line, false);
}

StreamPtr VaraTransport::connect(const ax25::Addr& remote, const ax25::Addr& local, std::string& error) {
    if (!up_) {
        error = name_ + " is " + status_;
        return StreamPtr();
    }
    if (current_) {
        error = name_ + ": VARA carries one connection at a time (busy with " + current_->remote + ")";
        return StreamPtr();
    }
    std::shared_ptr<VaraStream> s(new VaraStream(this, false));
    s->remote = remote.str();
    s->local = (local.empty() ? mycall_ : local).str();
    current_ = s;
    command("CONNECT " + s->local + " " + s->remote);
    std::shared_ptr<bool> alive = alive_;
    connectTimer_ = loop_.after(p_.connectTimeout * 1000, [this, alive, s]() {
        if (!*alive) return;
        connectTimer_ = 0;
        if (current_ == s && s->state() == Stream::Connecting) {
            command("ABORT");
            current_.reset();
            s->ended("timeout");
        }
    });
    return s;
}

void VaraTransport::streamSend(const std::uint8_t* d, std::size_t n) {
    if (!data_) return;
    stats_.bytesOut += n;
    data_->send(d, n);
}

void VaraTransport::streamClose() {
    if (!current_) return;
    if (current_->state() != Stream::Closing) return;
    command("DISCONNECT");
    std::shared_ptr<bool> alive = alive_;
    std::shared_ptr<VaraStream> s = current_;
    abortTimer_ = loop_.after(30000, [this, alive, s]() {
        if (!*alive) return;
        abortTimer_ = 0;
        if (current_ == s) {
            command("ABORT");
            current_.reset();
            s->ended("aborted");
        }
    });
}

int VaraTransport::sessions() const { return current_ && current_->state() != Stream::Closed ? 1 : 0; }

}  // namespace axn
