// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/services/HostService.cpp
//  Layer:  Services (the local host API)
//
//  What this file does
//  -------------------
//  HostService.h.  A client in command mode owns its Socket; once a session
//  starts, a Pipe owns it.  LISTEN binds the SSID while someone waits on it
//  (several clients may wait on one SSID: each call goes to the first).
// ============================================================================
#include "services/HostService.h"

#include "core/Log.h"

namespace axn {

struct HostService::Client {
    std::unique_ptr<Socket> socket;
    std::unique_ptr<Pipe> pipe;
    LineSplitter lines;
    bool monitor, waiting;
    int listenSsid;
    std::string ahead;  // lines typed while a CONNECT / OPEN is pending: data (ended by CR)
    Client() : monitor(false), waiting(false), listenSsid(-1) {}
};

HostService::HostService(Stack& stack, PeerLinks* peers, int maxClients)
    : stack_(stack), peers_(peers), max_(maxClients), listener_(stack.loop()), alive_(new bool(true)) {
    uiHandler_ = stack_.onUi([this](Transport& t, const ax25::Frame& f) {
        std::string text;
        for (std::size_t i = 0; i < f.info.size(); ++i) text += f.info[i] >= 32 && f.info[i] < 127 ? static_cast<char>(f.info[i]) : '.';
        char pid[8];
        std::snprintf(pid, sizeof pid, "%02X", f.pid);
        const std::string line = "UI " + t.name() + " " + f.src.str() + " " + f.dest.str() + " " + pid + " " + text + "\r\n";
        for (std::map<Client*, std::unique_ptr<Client> >::iterator i = clients_.begin(); i != clients_.end(); ++i)
            if (i->second->monitor && !i->second->pipe && i->second->socket) i->second->socket->send(line);
    });
    monHandler_ = stack_.onMonitor([this](Transport& t, const std::string& l, bool tx) {
        const std::string line = std::string("MON ") + t.name() + (tx ? " TX " : " RX ") + l + "\r\n";
        for (std::map<Client*, std::unique_ptr<Client> >::iterator i = clients_.begin(); i != clients_.end(); ++i)
            if (i->second->monitor && !i->second->pipe && i->second->socket) i->second->socket->send(line);
    });
}

HostService::~HostService() {
    *alive_ = false;
    stack_.removeHandler(uiHandler_);
    stack_.removeHandler(monHandler_);
    for (std::map<int, std::vector<Client*> >::iterator i = listening_.begin(); i != listening_.end(); ++i) stack_.unbind(i->first);
    clients_.clear();
}

bool HostService::listen(const std::string& host, int port, std::string& error) {
    if (!listener_.listen(host, port, error)) return false;
    std::shared_ptr<bool> alive = alive_;
    listener_.onAccept = [this, alive](int fd) {
        if (!*alive) return;
        std::unique_ptr<Client> c(new Client);
        c->socket.reset(new Socket(stack_.loop(), fd));
        if (static_cast<int>(clients_.size()) >= max_) {
            c->socket->send("ERR too many clients\r\n");
            Socket* p = c->socket.release();
            p->close(true);
            stack_.loop().after(6000, [p]() { delete p; });
            return;
        }
        Client* key = c.get();
        c->socket->onData = [this, alive, key](const char* d, std::size_t n) {
            if (!*alive || !clients_.count(key)) return;
            std::vector<std::string> got;
            key->lines.feed(d, n, [&got](const std::string& l) { got.push_back(l); });
            for (std::size_t i = 0; i < got.size(); ++i) {
                if (!clients_.count(key) || key->pipe || !key->socket) return;
                if (key->waiting) key->ahead += got[i] + "\r";  // (a session is starting: the rest is data)
                else command(key, got[i]);
            }
        };
        c->socket->onClose = [this, alive, key](const std::string&) {
            if (*alive) stack_.loop().post([this, alive, key]() {
                if (*alive) drop(key);
            });
        };
        c->socket->send("AX25NET/1 " + stack_.mycall().str() + " ready (HELP for commands)\r\n");
        clients_[key] = std::move(c);
    };
    log::info("host", "API on " + listener_.address());
    return true;
}

void HostService::drop(Client* c) {
    if (!clients_.count(c)) return;
    if (c->listenSsid >= 0) {
        std::vector<Client*>& v = listening_[c->listenSsid];
        for (std::size_t i = 0; i < v.size(); ++i)
            if (v[i] == c) {
                v.erase(v.begin() + static_cast<long>(i));
                break;
            }
        if (v.empty()) {
            stack_.unbind(c->listenSsid);
            listening_.erase(c->listenSsid);
        }
    }
    clients_.erase(c);
}

void HostService::startPipe(Client* c, StreamPtr s) {
    std::shared_ptr<bool> alive = alive_;
    // the remaining partial line (typed ahead) is data
    std::string ahead = c->ahead + c->lines.partial();
    c->ahead.clear();
    c->waiting = false;
    c->lines.clear();
    if (!ahead.empty()) s->send(ahead);
    c->pipe.reset(new Pipe(stack_.loop(), std::move(c->socket), s));
    c->pipe->onDone = [this, alive, c](const std::string&) {
        if (*alive) drop(c);
    };
}

void HostService::listenOn(Client* c, int ssid) {
    std::shared_ptr<bool> alive = alive_;
    if (!listening_.count(ssid)) {
        std::string err;
        if (!stack_.bind(ssid, "host LISTEN", [this, alive, ssid](StreamPtr s) {
                if (!*alive) return;
                std::vector<Client*>& v = listening_[ssid];
                if (v.empty()) {
                    s->close();
                    return;
                }
                Client* w = v.front();
                v.erase(v.begin());
                w->listenSsid = -1;
                if (v.empty()) {
                    listening_.erase(ssid);
                    stack_.loop().post([this, alive, ssid]() {
                        if (*alive && !listening_.count(ssid)) stack_.unbind(ssid);
                    });
                }
                s->service = "host";
                w->socket->send("CONNECTED " + s->remote + " " + s->via + "\r\n");
                startPipe(w, s);
            }, err)) {
            c->socket->send("ERR " + err + "\r\n");
            return;
        }
    }
    listening_[ssid].push_back(c);
    c->listenSsid = ssid;
    c->socket->send("OK LISTENING " + stack_.address(ssid).str() + "\r\n");
}

void HostService::command(Client* c, const std::string& raw) {
    const std::string line = trim(raw);
    if (line.empty()) return;
    const std::vector<std::string> w = words(line);
    const std::string cmd = upper(w[0]);
    Socket* out = c->socket.get();
    if (c->listenSsid >= 0 && cmd != "QUIT") {
        out->send("ERR listening: wait for a call or QUIT\r\n");
        return;
    }
    if (cmd == "HELP") {
        out->send("OK commands:\r\n"
                  "  CONNECT <CALL[-SSID]> [VIA <transport>]  a session to a station\r\n"
                  "  OPEN <peer> <service>                    a channel to a service at a peer\r\n"
                  "  LISTEN <SSID>                            wait for a station to call " +
                  stack_.mycall().str() + "-SSID\r\n"
                  "  UI <transport|*> <DEST> <text>           send a UI frame (PID F0)\r\n"
                  "  MONITOR ON|OFF                           every frame heard and sent, as MON lines\r\n"
                  "  STATUS  MYCALL  HELP  QUIT\r\n");
    } else if (cmd == "MYCALL") {
        out->send("OK " + stack_.mycall().str() + "\r\n");
    } else if (cmd == "QUIT" || cmd == "BYE") {
        out->send("OK 73\r\n");
        out->close(true);
    } else if (cmd == "MONITOR") {
        c->monitor = w.size() > 1 && upper(w[1]) == "ON";
        out->send(std::string("OK MONITOR ") + (c->monitor ? "ON" : "OFF") + "\r\n");
    } else if (cmd == "STATUS") {
        std::vector<Transport*> ts = stack_.transports();
        for (std::size_t i = 0; i < ts.size(); ++i)
            out->send("TRANSPORT " + ts[i]->name() + " " + ts[i]->type() + " " + ts[i]->endpoint() + " " + ts[i]->status() + "\r\n");
        std::vector<StreamPtr> ss = stack_.sessions();
        for (std::size_t i = 0; i < ss.size(); ++i)
            if (!ss[i]->closed())
                out->send("SESSION " + ss[i]->via + " " + ss[i]->local + " " + ss[i]->remote + " " + Stream::stateName(ss[i]->state()) + " " +
                          (ss[i]->service.empty() ? "-" : ss[i]->service) + "\r\n");
        if (peers_) {
            std::vector<Link*> ls = peers_->links();
            for (std::size_t i = 0; i < ls.size(); ++i)
                out->send("PEER " + ls[i]->def().name + " " + ls[i]->def().call + " " + Link::stateName(ls[i]->state()) + " " + std::to_string(ls[i]->channels()) + "\r\n");
        }
        out->send("OK\r\n");
    } else if (cmd == "CONNECT" || cmd == "C") {
        if (w.size() < 2) {
            out->send("ERR usage: CONNECT <CALL[-SSID]> [VIA <transport>]\r\n");
            return;
        }
        std::string via;
        if (w.size() >= 4 && upper(w[2]) == "VIA") via = w[3];
        std::string err;
        StreamPtr s = stack_.connect(w[1], via, err);
        if (!s) {
            out->send("ERR " + err + "\r\n");
            return;
        }
        s->service = "host";
        std::shared_ptr<bool> alive = alive_;
        // answer when the session is up (or failed); data typed before waits
        s->onConnect = [this, alive, c, s]() {
            if (!*alive || !clients_.count(c) || !c->socket) return;
            c->socket->send("OK CONNECTED " + s->remote + " " + s->via + "\r\n");
            startPipe(c, s);
        };
        s->onClose = [this, alive, c](const std::string& why) {
            if (!*alive || !clients_.count(c) || !c->socket) return;
            c->socket->send("ERR " + why + "\r\n");
            c->waiting = false;
            c->ahead.clear();
            c->socket->pauseReading(false);
        };
        c->waiting = true;
        if (s->connected()) s->onConnect();
    } else if (cmd == "OPEN") {
        if (w.size() < 3) {
            out->send("ERR usage: OPEN <peer> <service>\r\n");
            return;
        }
        std::string err;
        StreamPtr s = peers_ ? peers_->open(w[1], w[2], err) : StreamPtr();
        if (!peers_) err = "no peer links configured";
        if (!s) {
            out->send("ERR " + err + "\r\n");
            return;
        }
        std::shared_ptr<bool> alive = alive_;
        s->onConnect = [this, alive, c, s]() {
            if (!*alive || !clients_.count(c) || !c->socket) return;
            c->socket->send("OK CONNECTED " + s->remote + " " + s->via + "\r\n");
            startPipe(c, s);
        };
        s->onClose = [this, alive, c](const std::string& why) {
            if (!*alive || !clients_.count(c) || !c->socket) return;
            c->socket->send("ERR " + why + "\r\n");
            c->waiting = false;
            c->ahead.clear();
            c->socket->pauseReading(false);
        };
        c->waiting = true;
    } else if (cmd == "LISTEN") {
        long ssid = -1;
        if (w.size() < 2 || !toInt(w[1].find('-') != std::string::npos ? w[1].substr(w[1].find('-') + 1) : w[1], ssid) || ssid < 1 || ssid > 15) {
            out->send("ERR usage: LISTEN <SSID 1-15>\r\n");
            return;
        }
        listenOn(c, static_cast<int>(ssid));
    } else if (cmd == "UI") {
        if (w.size() < 3) {
            out->send("ERR usage: UI <transport|*> <DEST> <text>\r\n");
            return;
        }
        std::size_t at = line.find(w[2], line.find(w[1]) + w[1].size()) + w[2].size();
        std::string text = at < line.size() ? line.substr(at + 1) : std::string();
        std::string err;
        std::vector<std::uint8_t> info(text.begin(), text.end());
        if (stack_.sendUi(w[1], w[2], 0xF0, info, err)) out->send("OK\r\n");
        else out->send("ERR " + err + "\r\n");
    } else {
        out->send("ERR unknown command \"" + w[0] + "\" (HELP)\r\n");
    }
}

}  // namespace axn
