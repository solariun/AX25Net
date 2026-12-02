// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/irc/Server.cpp
//  Layer:  IRC (the server)
//
//  What this file does
//  -------------------
//  Server.h.  One table of users (local and remote alike, by nick) and one
//  of channels; local users have a Conn, remote ones the LinkConn they came
//  from.  Every change is applied here, shown to the local users it
//  concerns, and relayed to the other links (never back where it came
//  from).  Names on a link: a remote user is known there by the name its
//  server gave (remoteNick); here it may carry another (nick|1) when the
//  name was taken.  Case mapping: ASCII.
// ============================================================================
#include "irc/Server.h"

#include <cstdio>
#include <ctime>

#include "core/Log.h"

namespace axn {
namespace irc {

namespace {

const int kOp = 1, kVoice = 2;
const char* kVersion = "AX25Net-0.1";

long wallNow() { return static_cast<long>(std::time(0)); }

std::string nickOf(const std::string& prefix) { return prefix.substr(0, prefix.find('!')); }

// A server line as a packet terminal user reads it (chat mode); "" = nothing to show.
std::string chatText(const std::string& raw, const std::string& me, const std::string& server) {
    Message m;
    if (!Message::parse(raw, m)) return std::string();
    const std::string who = nickOf(m.prefix);
    const std::string& c = m.command;
    if (c == "PRIVMSG" || c == "NOTICE") {
        std::string text = m.param(1);
        const bool toChan = !m.param(0).empty() && (m.param(0)[0] == '#' || m.param(0)[0] == '&');
        bool action = false;
        if (!text.empty() && text[0] == '\x01') {
            if (startsWith(text, "\x01" "ACTION ")) {
                action = true;
                text = text.substr(8);
                if (!text.empty() && text[text.size() - 1] == '\x01') text.erase(text.size() - 1);
            } else {
                return std::string();  // other CTCP: nothing to show
            }
        }
        if (c == "NOTICE" && m.prefix.find('!') == std::string::npos) return "*** " + text;
        const std::string where = toChan ? "[" + m.param(0) + "] " : std::string();
        if (action) return where + "* " + who + " " + text;
        if (c == "NOTICE") return where + "-" + who + "- " + text;
        return toChan ? where + "<" + who + "> " + text : "*" + who + "* " + text;
    }
    if (c == "JOIN") return "*** " + (who == me ? std::string("you joined ") : who + " joined ") + m.param(0);
    if (c == "PART") return "*** " + who + " left " + m.param(0) + (m.param(1).empty() ? std::string() : " (" + m.param(1) + ")");
    if (c == "QUIT") return "*** " + who + " quit (" + m.param(0) + ")";
    if (c == "NICK") return "*** " + (who == me || m.param(0) == me ? std::string("you are") : who + " is") + " now known as " + m.param(0);
    if (c == "TOPIC") return "*** " + who + " set the topic of " + m.param(0) + ": " + m.param(1);
    if (c == "KICK") return "*** " + m.param(1) + " was kicked from " + m.param(0) + " by " + who + " (" + m.param(2) + ")";
    if (c == "MODE") {
        std::vector<std::string> rest(m.params.begin() + (m.params.empty() ? 0 : 1), m.params.end());
        return "*** " + who + " sets mode " + join(rest, " ") + " on " + m.param(0);
    }
    if (c == "ERROR") return "*** " + m.param(0);
    if (c == "PING" || c == "PONG" || c == "CAP") return std::string();
    if (c.size() == 3 && std::isdigit(static_cast<unsigned char>(c[0]))) {
        if (c == "353") return "*** on " + m.param(2) + ": " + m.param(3);
        if (c == "322") return "*** " + m.param(1) + " (" + m.param(2) + ") " + m.param(3);
        if (c == "321") return "*** channels:";
        if (c == "332") return "*** topic of " + m.param(1) + ": " + m.param(2);
        if (c == "331") return "*** " + m.param(1) + " has no topic";
        if (c == "352") return "*** " + m.param(5) + " (" + m.param(2) + "@" + m.param(3) + ") " + m.param(1) + " " + m.param(6);
        if (c == "311") return "*** " + m.param(1) + " is " + m.param(2) + "@" + m.param(3) + " (" + m.param(5) + ")";
        if (c == "312") return "*** " + m.param(1) + " on " + m.param(2) + " (" + m.param(3) + ")";
        if (c == "319") return "*** " + m.param(1) + " in " + m.param(2);
        if (c == "317") return "*** " + m.param(1) + " idle " + m.param(2) + " s";
        if (c == "301") return "*** " + m.param(1) + " is away: " + m.param(2);
        if (c == "001") return "*** " + m.param(1);
        if (c == "002" || c == "003" || c == "004" || c == "005" || c == "333" || c == "366" || c == "315" || c == "318" || c == "323" || c == "368" ||
            c == "369" || c == "329" || c == "375" || c == "376" || c == "251" || c == "254" || c == "255")
            return std::string();
        if (c == "372") return m.param(1);
        std::vector<std::string> rest(m.params.begin() + (m.params.empty() ? 0 : 1), m.params.end());
        return "*** " + join(rest, " ");
    }
    (void)server;
    return std::string();
}

const char* kChatHelp[] = {
    "*** chat commands:",
    "***   text            say it in the current channel",
    "***   /join #name     join (and switch to) a channel",
    "***   /part [#name]   leave a channel        /channel #name  switch to one you are in",
    "***   /msg nick text  a private message      /me text        an action",
    "***   /nick name      change your nick       /topic [text]   show or set the topic",
    "***   /names [#name]  who is there           /list           the channels",
    "***   /who #name      /whois nick            /away [text]    /quit [text]",
    "***   /raw LINE       an IRC command as is   (any other /COMMAND is sent as IRC)",
    0};

}  // namespace

struct Server::User {
    std::string nick, user, host, real, server, away, via;
    bool registered, invisible, passOk, chat;
    Conn* conn;
    LinkConn* link;
    std::string remoteNick;  // its name on its link
    std::set<std::string> chans;
    Ms signon, lastActive;
    long signonWall;
    std::string current;  // chat mode: where text goes
    User() : registered(false), invisible(false), passOk(false), chat(false), conn(0), link(0), signon(nowMs()), lastActive(nowMs()), signonWall(wallNow()) {}
};

struct Server::Conn {
    enum Mode { Undecided, Irc, Chat };
    std::unique_ptr<Socket> socket;
    StreamPtr stream;
    LineSplitter lines;
    User* user;
    Mode mode;
    bool closing, pinged;
    Ms created, lastRx, pingAt;
    Conn() : lines(512), user(0), mode(Irc), closing(false), pinged(false), created(nowMs()), lastRx(nowMs()), pingAt(0) {}
};

struct Server::Channel {
    std::string name, topic, topicBy, key;
    long topicAt, created;
    std::map<User*, int> members;
    bool t, n, m, s, persistent;
    Channel() : topicAt(0), created(wallNow()), t(true), n(true), m(false), s(false), persistent(false) {}
    std::string modes(bool withKey) const {
        std::string r = "+";
        if (n) r += 'n';
        if (t) r += 't';
        if (m) r += 'm';
        if (s) r += 's';
        if (!key.empty()) r += 'k';
        if (!key.empty() && withKey) r += " " + key;
        return r;
    }
};

struct Server::LinkConn {
    StreamPtr stream;
    std::string peer, server;
    LineSplitter lines;
    std::map<std::string, User*> users;  // lower remote name -> user
    bool closed;
    LinkConn() : lines(2048), closed(false) {}
};

// ---------------------------------------------------------------- setup

Server::Server(Loop& loop, const Config& cfg) : loop_(loop), cfg_(cfg), listener_(loop), created_(wallNow()), alive_(new bool(true)) {
    for (std::size_t i = 0; i < cfg_.channels.size(); ++i)
        if (validChannel(cfg_.channels[i])) makeChannel(cfg_.channels[i])->persistent = true;
    std::shared_ptr<bool> alive = alive_;
    timer_ = loop_.every(1000, [this, alive]() {
        if (*alive) tick();
    });
}

Server::~Server() {
    *alive_ = false;
    loop_.cancel(timer_);
    for (std::map<Conn*, std::unique_ptr<Conn> >::iterator i = conns_.begin(); i != conns_.end(); ++i)
        if (i->second->stream) {
            i->second->stream->onData = std::function<void(const std::uint8_t*, std::size_t)>();
            i->second->stream->onClose = std::function<void(const std::string&)>();
            i->second->stream->close();
        }
    for (std::map<LinkConn*, std::unique_ptr<LinkConn> >::iterator i = links_.begin(); i != links_.end(); ++i) {
        i->second->stream->onData = std::function<void(const std::uint8_t*, std::size_t)>();
        i->second->stream->onClose = std::function<void(const std::string&)>();
        i->second->stream->close();
    }
}

bool Server::listen(const std::string& host, int port, std::string& error) {
    if (!listener_.listen(host, port, error)) return false;
    std::shared_ptr<bool> alive = alive_;
    listener_.onAccept = [this, alive](int fd) {
        if (!*alive) return;
        Conn* c = addConn();
        c->socket.reset(new Socket(loop_, fd));
        c->mode = Conn::Irc;
        c->user->host = c->socket->peer().substr(0, c->socket->peer().rfind(':'));
        c->user->via = "tcp " + c->socket->peer();
        c->socket->onData = [this, alive, c](const char* d, std::size_t n) {
            if (!*alive || !conns_.count(c)) return;
            std::vector<std::string> got;
            c->lines.feed(d, n, [&got](const std::string& l) { got.push_back(l); });
            for (std::size_t i = 0; i < got.size() && conns_.count(c) && !c->closing; ++i) connInput(c, got[i]);
        };
        c->socket->onClose = [this, alive, c](const std::string& why) {
            if (*alive) loop_.post([this, alive, c, why]() {
                if (*alive && conns_.count(c)) dropConn(c, why == "closed by peer" ? "Connection closed" : why);
            });
        };
    };
    log::info("irc", cfg_.serverName + " on " + listener_.address());
    return true;
}

Server::Conn* Server::addConn() {
    std::unique_ptr<Conn> c(new Conn);
    std::unique_ptr<User> u(new User);
    u->conn = c.get();
    u->server = cfg_.serverName;
    c->user = u.get();
    Conn* raw = c.get();
    users_[u.get()] = std::move(u);
    conns_[raw] = std::move(c);
    return raw;
}

void Server::acceptStream(StreamPtr s) {
    Conn* c = addConn();
    c->stream = s;
    const std::string mode = lower(cfg_.axMode);
    c->mode = mode == "irc" ? Conn::Irc : mode == "chat" ? Conn::Chat : Conn::Undecided;
    c->user->host = s->remote + "." + s->kind;
    c->user->via = s->kind + " " + s->remote + " (" + s->via + ")";
    s->service = "irc";
    std::shared_ptr<bool> alive = alive_;
    s->onData = [this, alive, c](const std::uint8_t* d, std::size_t n) {
        if (!*alive || !conns_.count(c)) return;
        std::vector<std::string> got;
        c->lines.feed(reinterpret_cast<const char*>(d), n, [&got](const std::string& l) { got.push_back(l); });
        for (std::size_t i = 0; i < got.size() && conns_.count(c) && !c->closing; ++i) connInput(c, got[i]);
    };
    s->onClose = [this, alive, c](const std::string& why) {
        if (*alive) loop_.post([this, alive, c, why]() {
            if (*alive && conns_.count(c)) dropConn(c, why);
        });
    };
    if (c->mode == Conn::Chat) connInput(c, std::string());  // (registers at once)
}

void Server::sendTo(Conn* c, const std::string& raw) {
    if (!c || c->closing) return;
    if (c->socket) {
        c->socket->send(raw + "\r\n");
        return;
    }
    if (!c->stream) return;
    if (c->mode == Conn::Chat) {
        const std::string t = chatText(raw, c->user ? c->user->nick : std::string(), cfg_.serverName);
        if (!t.empty()) c->stream->send(t + "\r");
        return;
    }
    c->stream->send(raw + "\r\n");
}

void Server::dropConn(Conn* c, const std::string& reason) {
    if (!conns_.count(c)) return;
    User* u = c->user;
    c->user = 0;
    if (u) {
        u->conn = 0;
        if (u->registered) quit(u, reason, 0);
        else forgetUser(u);
    }
    if (!c->closing) {
        c->closing = true;
        if (c->socket) {
            c->socket->send("ERROR :Closing link: " + reason + "\r\n");
            c->socket->onClose = std::function<void(const std::string&)>();
            c->socket->onData = std::function<void(const char*, std::size_t)>();
            c->socket->close(true);
            Socket* sock = c->socket.release();
            loop_.after(6000, [sock]() { delete sock; });
        }
        if (c->stream) {
            c->stream->onData = std::function<void(const std::uint8_t*, std::size_t)>();
            c->stream->onClose = std::function<void(const std::string&)>();
            c->stream->close();
        }
    }
    conns_.erase(c);
}

void Server::tick() {
    const Ms now = nowMs();
    const Ms ping = static_cast<Ms>(cfg_.pingSeconds > 0 ? cfg_.pingSeconds : 120) * 1000;
    std::vector<Conn*> drop;
    std::vector<std::string> why;
    for (std::map<Conn*, std::unique_ptr<Conn> >::iterator i = conns_.begin(); i != conns_.end(); ++i) {
        Conn* c = i->first;
        if (!c->socket) continue;  // (no pings over the air: AX.25 has its own keep-alive)
        if (c->user && !c->user->registered && now - c->created > 120000) {
            drop.push_back(c);
            why.push_back("Registration timeout");
        } else if (c->pinged && now - c->pingAt > ping) {
            drop.push_back(c);
            why.push_back("Ping timeout");
        } else if (!c->pinged && now - c->lastRx > ping) {
            c->pinged = true;
            c->pingAt = now;
            sendTo(c, "PING :" + cfg_.serverName);
        }
    }
    for (std::size_t i = 0; i < drop.size(); ++i) dropConn(drop[i], why[i]);
}

void Server::event(const std::string& line) {
    if (onEvent) onEvent(line);
}

// ---------------------------------------------------------------- lookups

Server::User* Server::findUser(const std::string& nick) const {
    std::map<std::string, User*>::const_iterator i = nicks_.find(lower(nick));
    return i == nicks_.end() ? 0 : i->second;
}

Server::Channel* Server::findChannel(const std::string& name) const {
    std::map<std::string, std::unique_ptr<Channel> >::const_iterator i = chans_.find(lower(name));
    return i == chans_.end() ? 0 : i->second.get();
}

Server::Channel* Server::makeChannel(const std::string& name) {
    Channel* ch = findChannel(name);
    if (ch) return ch;
    std::unique_ptr<Channel> c(new Channel);
    c->name = name;
    ch = c.get();
    chans_[lower(name)] = std::move(c);
    return ch;
}

bool Server::validNick(const std::string& n) const {
    if (n.empty() || static_cast<int>(n.size()) > cfg_.nickLen) return false;
    for (std::size_t i = 0; i < n.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(n[i]);
        const bool special = std::string("[]\\`_^{|}").find(static_cast<char>(ch)) != std::string::npos;
        // (a callsign may start with a digit: 2E0ABC, 9A1AA)
        if (!(std::isalnum(ch) || special || (i > 0 && ch == '-'))) return false;
    }
    return true;
}

bool Server::validChannel(const std::string& n) {
    if (n.size() < 2 || n.size() > 50 || (n[0] != '#' && n[0] != '&')) return false;
    return n.find_first_of(" ,\x07:") == std::string::npos;
}

std::string Server::prefixOf(const User* u) const { return u->nick + "!" + (u->user.empty() ? "user" : u->user) + "@" + (u->host.empty() ? "unknown" : u->host); }

void Server::numeric(User* u, const std::string& code, const std::vector<std::string>& params) {
    if (!u || !u->conn) return;
    Message m;
    m.prefix = cfg_.serverName;
    m.command = code;
    m.params.push_back(u->nick.empty() ? "*" : u->nick);
    m.params.insert(m.params.end(), params.begin(), params.end());
    sendTo(u->conn, m.str(true));
}

void Server::numeric(User* u, const std::string& code, const std::string& text) { numeric(u, code, std::vector<std::string>(1, text)); }

void Server::toChannel(Channel* ch, const std::string& raw, User* except) {
    for (std::map<User*, int>::iterator i = ch->members.begin(); i != ch->members.end(); ++i)
        if (i->first != except && i->first->conn) sendTo(i->first->conn, raw);
}

void Server::forgetUser(User* u) {
    if (!u->nick.empty()) {
        std::map<std::string, User*>::iterator n = nicks_.find(lower(u->nick));
        if (n != nicks_.end() && n->second == u) nicks_.erase(n);
        if (u->registered) {
            Gone g = {u->nick, u->user, u->host, u->real};
            whowas_.push_back(g);
            if (whowas_.size() > 100) whowas_.erase(whowas_.begin());
        }
    }
    if (u->link) u->link->users.erase(lower(u->remoteNick));
    if (u->conn) u->conn->user = 0;
    users_.erase(u);
}

// ---------------------------------------------------------------- input

void Server::connInput(Conn* c, const std::string& line) {
    c->lastRx = nowMs();
    c->pinged = false;
    User* u = c->user;
    if (!u) return;
    if (c->mode == Conn::Undecided) {
        // auto: an IRC client opens with one of these; anything else is a person typing
        const std::string w = upper(words(line).empty() ? std::string() : words(line)[0]);
        c->mode = (w == "NICK" || w == "USER" || w == "PASS" || w == "CAP") ? Conn::Irc : Conn::Chat;
    }
    if (c->mode == Conn::Chat) {
        chatInput(u, line);
        return;
    }
    Message m;
    if (trim(line).empty() || !Message::parse(line, m)) return;
    command(u, m);
}

void Server::chatInput(User* u, const std::string& raw) {
    Conn* c = u->conn;
    if (!u->registered) {
        // the station's callsign is its nick (CALL, else CALL-SSID, else CALL_2 ...)
        const std::string call = c->stream ? c->stream->remote : std::string("guest");
        const std::string base = call.substr(0, call.find('-'));
        std::string nick = base;
        for (int k = 2; findUser(nick) || !validNick(nick); ++k) {
            nick = k == 2 && call != base ? call : base + "_" + std::to_string(k);
            if (k > 50) break;
        }
        u->chat = true;
        u->nick = nick;
        nicks_[lower(nick)] = u;
        u->user = lower(base);
        u->real = call;
        u->passOk = true;
        tryRegister(u);
        if (!u->registered || !u->conn) return;
        sendTo(c, "NOTICE " + nick + " :Welcome to " + cfg_.network + " chat on " + cfg_.serverName + ", " + nick + ". /help for commands.");
        if (!cfg_.defaultChannel.empty() && validChannel(cfg_.defaultChannel)) {
            Message j;
            j.command = "JOIN";
            j.params.push_back(cfg_.defaultChannel);
            cmdJoin(u, j);
        }
        if (trim(raw).empty()) return;
    }
    const std::string line = trim(raw);
    if (line.empty()) return;
    if (line[0] != '/' || startsWith(line, "//")) {
        const std::string text = line[0] == '/' ? line.substr(1) : line;
        if (u->current.empty() || !u->chans.count(lower(u->current))) {
            sendTo(c, "NOTICE " + u->nick + " :join a channel first: /join #name");
            return;
        }
        Message m;
        m.command = "PRIVMSG";
        m.params.push_back(u->current);
        m.params.push_back(text);
        cmdMessage(u, m);
        return;
    }
    const std::vector<std::string> w = words(line.substr(1));
    if (w.empty()) return;
    const std::string cmd = upper(w[0]);
    const std::size_t afterCmd = line.find(w[0]) + w[0].size();
    const std::string rest = afterCmd < line.size() ? trim(line.substr(afterCmd)) : std::string();
    Message m;
    if (cmd == "HELP" || cmd == "H" || cmd == "?") {
        for (int i = 0; kChatHelp[i]; ++i) c->stream->send(std::string(kChatHelp[i]) + "\r");
        return;
    }
    if (cmd == "CHANNEL" || cmd == "SWITCH" || cmd == "C") {
        if (w.size() > 1 && u->chans.count(lower(w[1]))) {
            Channel* ch = findChannel(w[1]);
            u->current = ch ? ch->name : w[1];
            sendTo(c, "NOTICE " + u->nick + " :now talking in " + u->current);
        } else {
            sendTo(c, "NOTICE " + u->nick + " :you are in: " + axn::join(std::vector<std::string>(u->chans.begin(), u->chans.end()), " "));
        }
        return;
    }
    if (cmd == "MSG" || cmd == "QUERY") {
        if (w.size() < 3) return sendTo(c, "NOTICE " + u->nick + " :usage: /msg nick text");
        m.command = "PRIVMSG";
        m.params.push_back(w[1]);
        m.params.push_back(trim(rest.substr(rest.find(w[1]) + w[1].size())));
    } else if (cmd == "ME") {
        if (u->current.empty()) return;
        m.command = "PRIVMSG";
        m.params.push_back(u->current);
        m.params.push_back("\x01" "ACTION " + rest + "\x01");
    } else if (cmd == "PART" || cmd == "LEAVE") {
        m.command = "PART";
        m.params.push_back(w.size() > 1 && (w[1][0] == '#' || w[1][0] == '&') ? w[1] : u->current);
        if (w.size() > 2) m.params.push_back(trim(rest.substr(rest.find(w[1]) + w[1].size())));
    } else if (cmd == "TOPIC") {
        m.command = "TOPIC";
        if (w.size() > 1 && (w[1][0] == '#' || w[1][0] == '&')) {
            m.params.push_back(w[1]);
            const std::string t = trim(rest.substr(rest.find(w[1]) + w[1].size()));
            if (!t.empty()) m.params.push_back(t);
        } else {
            m.params.push_back(u->current);
            if (!rest.empty()) m.params.push_back(rest);
        }
    } else if (cmd == "NAMES" || cmd == "WHO") {
        m.command = cmd;
        m.params.push_back(w.size() > 1 ? w[1] : u->current);
    } else if (cmd == "AWAY" || cmd == "QUIT") {
        m.command = cmd;
        if (!rest.empty()) m.params.push_back(rest);
    } else if (cmd == "RAW" || cmd == "QUOTE") {
        if (!Message::parse(rest, m)) return;
    } else {
        // /join /nick /list /whois /mode /kick ...: as IRC
        if (!Message::parse(line.substr(1), m)) return;
    }
    command(u, m);
}

void Server::command(User* u, const Message& m) {
    const std::string& c = m.command;
    u->lastActive = nowMs();
    if (c == "PASS") {
        if (u->registered) return numeric(u, "462", "You may not reregister");
        u->passOk = cfg_.password.empty() || m.param(0) == cfg_.password;
        return;
    }
    if (c == "NICK") return cmdNick(u, m);
    if (c == "USER") {
        if (u->registered) return numeric(u, "462", "You may not reregister");
        if (m.params.size() < 4) return numeric(u, "461", std::vector<std::string>{"USER", "Not enough parameters"});
        u->user = m.param(0).substr(0, 10);
        u->real = m.param(3);
        return tryRegister(u);
    }
    if (c == "CAP") {
        const std::string sub = upper(m.param(0));
        if (sub == "LS" || sub == "LIST") sendTo(u->conn, ":" + cfg_.serverName + " CAP " + (u->nick.empty() ? "*" : u->nick) + " " + sub + " :");
        else if (sub == "REQ") sendTo(u->conn, ":" + cfg_.serverName + " CAP " + (u->nick.empty() ? "*" : u->nick) + " NAK :" + m.param(1));
        return;
    }
    if (c == "PING") return sendTo(u->conn, ":" + cfg_.serverName + " PONG " + cfg_.serverName + " :" + m.param(0));
    if (c == "PONG") return;
    if (c == "QUIT") {
        Conn* conn = u->conn;
        return dropConn(conn, m.params.empty() ? "Quit" : "Quit: " + m.param(0));
    }
    if (!u->registered) return numeric(u, "451", "You have not registered");
    if (c == "JOIN") return cmdJoin(u, m);
    if (c == "PART") return cmdPart(u, m);
    if (c == "PRIVMSG" || c == "NOTICE") return cmdMessage(u, m);
    if (c == "TOPIC") return cmdTopic(u, m);
    if (c == "NAMES") {
        if (m.params.empty()) return numeric(u, "366", std::vector<std::string>{"*", "End of /NAMES list"});
        std::vector<std::string> list = split(m.param(0), ',');
        for (std::size_t i = 0; i < list.size(); ++i) cmdNames(u, list[i]);
        return;
    }
    if (c == "LIST") return cmdList(u, m);
    if (c == "WHO") return cmdWho(u, m);
    if (c == "WHOIS") return cmdWhois(u, m);
    if (c == "WHOWAS") {
        bool any = false;
        for (std::size_t i = whowas_.size(); i-- > 0;)
            if (lower(whowas_[i].nick) == lower(m.param(0))) {
                numeric(u, "314", std::vector<std::string>{whowas_[i].nick, whowas_[i].user, whowas_[i].host, "*", whowas_[i].real});
                any = true;
                break;
            }
        if (!any) numeric(u, "406", std::vector<std::string>{m.param(0), "There was no such nickname"});
        return numeric(u, "369", std::vector<std::string>{m.param(0), "End of WHOWAS"});
    }
    if (c == "MODE") return cmdMode(u, m);
    if (c == "KICK") return cmdKick(u, m);
    if (c == "MOTD") return motd(u);
    if (c == "LUSERS") return lusers(u);
    if (c == "VERSION") return numeric(u, "351", std::vector<std::string>{std::string(kVersion) + ".", cfg_.serverName, "AX.25 / TCP-IP / IRC for amateur radio"});
    if (c == "TIME") {
        char b[64];
        std::time_t t = std::time(0);
        std::strftime(b, sizeof b, "%a %b %d %Y %H:%M:%S %Z", std::localtime(&t));
        return numeric(u, "391", std::vector<std::string>{cfg_.serverName, b});
    }
    if (c == "AWAY") {
        u->away = m.param(0);
        const std::string away = u->away;
        toLinks("AWAY", [this, u, away](LinkConn* l) { return "AWAY " + nameOn(u, l) + " :" + away; }, 0);
        return numeric(u, u->away.empty() ? "305" : "306", u->away.empty() ? "You are no longer marked as being away" : "You have been marked as being away");
    }
    if (c == "ISON") {
        std::vector<std::string> on;
        for (std::size_t i = 0; i < m.params.size(); ++i) {
            std::vector<std::string> ws = words(m.params[i]);
            for (std::size_t k = 0; k < ws.size(); ++k)
                if (User* x = findUser(ws[k]))
                    if (x->registered) on.push_back(x->nick);
        }
        return numeric(u, "303", axn::join(on, " "));
    }
    if (c == "USERHOST") {
        std::vector<std::string> out;
        for (std::size_t i = 0; i < m.params.size() && i < 5; ++i)
            if (User* x = findUser(m.params[i])) out.push_back(x->nick + "=" + (x->away.empty() ? "+" : "-") + x->user + "@" + x->host);
        return numeric(u, "302", axn::join(out, " "));
    }
    numeric(u, "421", std::vector<std::string>{c, "Unknown command"});
}

// ---------------------------------------------------------------- registration

void Server::tryRegister(User* u) {
    if (u->registered || u->nick.empty() || u->user.empty()) return;
    if (!cfg_.password.empty() && !u->passOk) {
        numeric(u, "464", "Password incorrect");
        Conn* c = u->conn;
        if (c) dropConn(c, "Bad password");
        return;
    }
    if (userCount() >= cfg_.maxUsers) {
        Conn* c = u->conn;
        if (c) {
            sendTo(c, "ERROR :Server full");
            dropConn(c, "Server full");
        }
        return;
    }
    u->registered = true;
    u->server = cfg_.serverName;
    u->signon = nowMs();
    u->signonWall = wallNow();
    welcome(u);
    toLinks("UNICK", [u](LinkConn*) { return "UNICK " + u->nick + " " + u->user + " " + u->host + " " + u->server + " :" + u->real; }, 0);
    log::info("irc", u->nick + " registered (" + u->via + ")");
    event("*** " + u->nick + " connected (" + u->via + ")");
}

void Server::welcome(User* u) {
    numeric(u, "001", "Welcome to the " + cfg_.network + " IRC network " + prefixOf(u));
    numeric(u, "002", "Your host is " + cfg_.serverName + ", running version " + kVersion);
    char b[64];
    std::time_t t = created_;
    std::strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
    numeric(u, "003", std::string("This server was created ") + b);
    numeric(u, "004", std::vector<std::string>{cfg_.serverName, kVersion, "i", "kmnostv"});
    numeric(u, "005", std::vector<std::string>{"CHANTYPES=#&", "PREFIX=(ov)@+", "CHANMODES=,k,,mnst", "NICKLEN=" + std::to_string(cfg_.nickLen),
                                               "TOPICLEN=" + std::to_string(cfg_.topicLen), "CHANLIMIT=#&:" + std::to_string(cfg_.maxChannels),
                                               "NETWORK=" + cfg_.network, "CASEMAPPING=ascii", "are supported by this server"});
    lusers(u);
    motd(u);
}

void Server::lusers(User* u) {
    numeric(u, "251", "There are " + std::to_string(userCount()) + " users and 0 invisible on " + std::to_string(links_.size() + 1) + " servers");
    numeric(u, "254", std::vector<std::string>{std::to_string(chans_.size()), "channels formed"});
    int local = 0;
    for (std::map<User*, std::unique_ptr<User> >::const_iterator i = users_.begin(); i != users_.end(); ++i)
        if (i->first->registered && i->first->conn) ++local;
    numeric(u, "255", "I have " + std::to_string(local) + " clients and " + std::to_string(links_.size()) + " servers");
}

void Server::motd(User* u) {
    std::string text = cfg_.motd;
    for (std::size_t p; (p = text.find("\\n")) != std::string::npos;) text.replace(p, 2, "\n");
    if (trim(text).empty()) return numeric(u, "422", "MOTD File is missing");
    numeric(u, "375", "- " + cfg_.serverName + " Message of the day -");
    std::vector<std::string> lines = split(text, '\n', false);
    for (std::size_t i = 0; i < lines.size(); ++i) numeric(u, "372", "- " + lines[i]);
    numeric(u, "376", "End of /MOTD command");
}

int Server::userCount() const {
    int n = 0;
    for (std::map<User*, std::unique_ptr<User> >::const_iterator i = users_.begin(); i != users_.end(); ++i)
        if (i->first->registered) ++n;
    return n;
}

// ---------------------------------------------------------------- commands

void Server::cmdNick(User* u, const Message& m) {
    if (m.params.empty() || m.param(0).empty()) return numeric(u, "431", "No nickname given");
    const std::string nick = m.param(0);
    if (!validNick(nick)) return numeric(u, "432", std::vector<std::string>{nick, "Erroneous nickname"});
    User* other = findUser(nick);
    if (other && other != u) return numeric(u, "433", std::vector<std::string>{nick, "Nickname is already in use"});
    if (!u->registered) {
        if (!u->nick.empty()) nicks_.erase(lower(u->nick));
        u->nick = nick;
        nicks_[lower(nick)] = u;
        return tryRegister(u);
    }
    if (nick == u->nick) return;
    rename(u, nick, 0);
}

void Server::rename(User* u, const std::string& nick, LinkConn* from) {
    const std::string oldPrefix = prefixOf(u), oldNick = u->nick;
    // who sees it: everyone sharing a channel, and the user
    std::set<User*> seen;
    if (u->conn) seen.insert(u);
    for (std::set<std::string>::iterator c = u->chans.begin(); c != u->chans.end(); ++c)
        if (Channel* ch = findChannel(*c))
            for (std::map<User*, int>::iterator i = ch->members.begin(); i != ch->members.end(); ++i)
                if (i->first->conn) seen.insert(i->first);
    nicks_.erase(lower(oldNick));
    u->nick = nick;
    nicks_[lower(nick)] = u;
    for (std::set<User*>::iterator i = seen.begin(); i != seen.end(); ++i) sendTo((*i)->conn, ":" + oldPrefix + " NICK :" + nick);
    toLinks("NICK", [oldNick, nick](LinkConn*) { return "NICK " + oldNick + " " + nick; }, from);
    event("*** " + oldNick + " is now known as " + nick);
}

void Server::cmdJoin(User* u, const Message& m) {
    if (m.params.empty()) return numeric(u, "461", std::vector<std::string>{"JOIN", "Not enough parameters"});
    if (m.param(0) == "0") {
        std::set<std::string> all = u->chans;
        for (std::set<std::string>::iterator i = all.begin(); i != all.end(); ++i)
            if (Channel* ch = findChannel(*i)) part(u, ch, "Left all channels", 0);
        return;
    }
    std::vector<std::string> names = split(m.param(0), ','), keys = split(m.param(1), ',', false);
    for (std::size_t i = 0; i < names.size(); ++i) {
        const std::string& name = names[i];
        if (!validChannel(name)) {
            numeric(u, "403", std::vector<std::string>{name, "No such channel"});
            continue;
        }
        if (u->chans.count(lower(name))) {
            if (u->chat) u->current = findChannel(name)->name;
            continue;
        }
        if (static_cast<int>(u->chans.size()) >= cfg_.maxChannels) {
            numeric(u, "405", std::vector<std::string>{name, "You have joined too many channels"});
            continue;
        }
        Channel* ch = findChannel(name);
        if (ch && !ch->key.empty() && (i >= keys.size() || keys[i] != ch->key)) {
            numeric(u, "475", std::vector<std::string>{name, "Cannot join channel (+k)"});
            continue;
        }
        if (!ch) ch = makeChannel(name);
        join(u, ch, 0);
        if (u->chat) u->current = ch->name;
        if (!ch->topic.empty()) {
            numeric(u, "332", std::vector<std::string>{ch->name, ch->topic});
            numeric(u, "333", std::vector<std::string>{ch->name, ch->topicBy, std::to_string(ch->topicAt)});
        }
        cmdNames(u, ch->name);
    }
}

void Server::join(User* u, Channel* ch, LinkConn* from) {
    bool localMembers = false;
    for (std::map<User*, int>::iterator i = ch->members.begin(); i != ch->members.end(); ++i)
        if (i->first->conn) localMembers = true;
    // the first local user in a channel with no local users is its operator
    ch->members[u] = (u->conn && !localMembers && ch->members.empty()) ? kOp : 0;
    u->chans.insert(lower(ch->name));
    toChannel(ch, ":" + prefixOf(u) + " JOIN " + ch->name, 0);
    const std::string name = ch->name;
    toLinks("JOIN", [this, u, name](LinkConn* l) { return "JOIN " + nameOn(u, l) + " " + name; }, from);
    event("[" + ch->name + "] *** " + u->nick + " joined");
}

void Server::cmdPart(User* u, const Message& m) {
    if (m.params.empty() || m.param(0).empty()) return numeric(u, "461", std::vector<std::string>{"PART", "Not enough parameters"});
    std::vector<std::string> names = split(m.param(0), ',');
    for (std::size_t i = 0; i < names.size(); ++i) {
        Channel* ch = findChannel(names[i]);
        if (!ch) {
            numeric(u, "403", std::vector<std::string>{names[i], "No such channel"});
            continue;
        }
        if (!ch->members.count(u)) {
            numeric(u, "442", std::vector<std::string>{ch->name, "You're not on that channel"});
            continue;
        }
        part(u, ch, m.param(1), 0);
    }
}

void Server::part(User* u, Channel* ch, const std::string& reason, LinkConn* from, const std::string& kind, User* by) {
    const std::string name = ch->name;
    if (kind == "KICK") {
        toChannel(ch, ":" + prefixOf(by) + " KICK " + name + " " + u->nick + " :" + reason, 0);
        toLinks("KICK", [this, by, u, name, reason](LinkConn* l) { return "KICK " + nameOn(by, l) + " " + name + " " + nameOn(u, l) + " :" + reason; }, from);
        event("[" + name + "] *** " + u->nick + " was kicked by " + by->nick + " (" + reason + ")");
    } else {
        toChannel(ch, ":" + prefixOf(u) + " PART " + name + (reason.empty() ? std::string() : " :" + reason), 0);
        toLinks("PART", [this, u, name, reason](LinkConn* l) { return "PART " + nameOn(u, l) + " " + name + " :" + reason; }, from);
        event("[" + name + "] *** " + u->nick + " left" + (reason.empty() ? std::string() : " (" + reason + ")"));
    }
    ch->members.erase(u);
    u->chans.erase(lower(name));
    if (u->chat && lower(u->current) == lower(name)) u->current = u->chans.empty() ? std::string() : findChannel(*u->chans.begin())->name;
    if (ch->members.empty() && !ch->persistent) chans_.erase(lower(name));
}

void Server::quit(User* u, const std::string& reason, LinkConn* from) {
    std::set<User*> seen;
    for (std::set<std::string>::iterator c = u->chans.begin(); c != u->chans.end(); ++c)
        if (Channel* ch = findChannel(*c))
            for (std::map<User*, int>::iterator i = ch->members.begin(); i != ch->members.end(); ++i)
                if (i->first != u && i->first->conn) seen.insert(i->first);
    const std::string p = prefixOf(u);
    for (std::set<User*>::iterator i = seen.begin(); i != seen.end(); ++i) sendTo((*i)->conn, ":" + p + " QUIT :" + reason);
    if (u->registered) toLinks("QUIT", [this, u, reason](LinkConn* l) { return "QUIT " + nameOn(u, l) + " :" + reason; }, from);
    std::set<std::string> chans = u->chans;
    for (std::set<std::string>::iterator c = chans.begin(); c != chans.end(); ++c)
        if (Channel* ch = findChannel(*c)) {
            ch->members.erase(u);
            if (ch->members.empty() && !ch->persistent) chans_.erase(*c);
        }
    if (u->registered) {
        log::info("irc", u->nick + " quit (" + reason + ")");
        event("*** " + u->nick + " quit (" + reason + ")");
    }
    forgetUser(u);
}

void Server::cmdMessage(User* u, const Message& m) {
    if (m.params.empty()) return numeric(u, "411", "No recipient given (" + m.command + ")");
    if (m.params.size() < 2 || m.param(1).empty()) return numeric(u, "412", "No text to send");
    std::vector<std::string> targets = split(m.param(0), ',');
    for (std::size_t i = 0; i < targets.size() && i < 5; ++i) deliver(u, m.command, targets[i], m.param(1), 0);
}

void Server::deliver(User* from, const std::string& command, const std::string& target, const std::string& text, LinkConn* via) {
    const bool notice = command == "NOTICE";
    if (!target.empty() && (target[0] == '#' || target[0] == '&')) {
        Channel* ch = findChannel(target);
        if (!ch) {
            if (!via && !notice) numeric(from, "403", std::vector<std::string>{target, "No such channel"});
            return;
        }
        if (!via) {
            std::map<User*, int>::iterator me = ch->members.find(from);
            if ((ch->n && me == ch->members.end()) || (ch->m && (me == ch->members.end() || !me->second))) {
                if (!notice) numeric(from, "404", std::vector<std::string>{ch->name, "Cannot send to channel"});
                return;
            }
        }
        toChannel(ch, ":" + prefixOf(from) + " " + command + " " + ch->name + " :" + text, from);
        const std::string name = ch->name;
        for (std::map<LinkConn*, std::unique_ptr<LinkConn> >::iterator l = links_.begin(); l != links_.end(); ++l)
            if (l->first != via && !l->first->closed && channelHasLinkMembers(ch, l->first))
                linkSend(l->first, command + " " + nameOn(from, l->first) + " " + name + " :" + text);
        std::string shown = text;
        if (startsWith(shown, "\x01" "ACTION ")) event("[" + name + "] * " + from->nick + " " + shown.substr(8, shown.size() > 9 ? shown.size() - 9 : 0));
        else event("[" + name + "] " + (notice ? "-" + from->nick + "- " : "<" + from->nick + "> ") + shown);
        return;
    }
    User* to = findUser(target);
    if (!to || !to->registered) {
        if (!via && !notice) numeric(from, "401", std::vector<std::string>{target, "No such nick/channel"});
        return;
    }
    if (to->conn) {
        sendTo(to->conn, ":" + prefixOf(from) + " " + command + " " + to->nick + " :" + text);
        if (!via && !notice && !to->away.empty()) numeric(from, "301", std::vector<std::string>{to->nick, to->away});
    } else if (to->link && to->link != via) {
        linkSend(to->link, command + " " + nameOn(from, to->link) + " " + nameOn(to, to->link) + " :" + text);
    }
    event("[private] " + from->nick + " -> " + to->nick + ": " + text);
}

void Server::cmdTopic(User* u, const Message& m) {
    if (m.params.empty()) return numeric(u, "461", std::vector<std::string>{"TOPIC", "Not enough parameters"});
    Channel* ch = findChannel(m.param(0));
    if (!ch) return numeric(u, "403", std::vector<std::string>{m.param(0), "No such channel"});
    if (m.params.size() < 2) {
        if (ch->topic.empty()) return numeric(u, "331", std::vector<std::string>{ch->name, "No topic is set"});
        numeric(u, "332", std::vector<std::string>{ch->name, ch->topic});
        return numeric(u, "333", std::vector<std::string>{ch->name, ch->topicBy, std::to_string(ch->topicAt)});
    }
    std::map<User*, int>::iterator me = ch->members.find(u);
    if (me == ch->members.end()) return numeric(u, "442", std::vector<std::string>{ch->name, "You're not on that channel"});
    if (ch->t && !(me->second & kOp)) return numeric(u, "482", std::vector<std::string>{ch->name, "You're not channel operator"});
    setTopic(u, ch, m.param(1).substr(0, static_cast<std::size_t>(cfg_.topicLen)), 0);
}

void Server::setTopic(User* by, Channel* ch, const std::string& topic, LinkConn* via) {
    ch->topic = topic;
    ch->topicBy = by ? by->nick : cfg_.serverName;
    ch->topicAt = wallNow();
    toChannel(ch, ":" + (by ? prefixOf(by) : cfg_.serverName) + " TOPIC " + ch->name + " :" + topic, 0);
    const std::string name = ch->name;
    toLinks("TOPIC", [this, by, name, topic](LinkConn* l) { return "TOPIC " + (by ? nameOn(by, l) : std::string("*")) + " " + name + " :" + topic; }, via);
    event("[" + name + "] *** topic: " + topic + " (" + ch->topicBy + ")");
}

void Server::cmdNames(User* u, const std::string& chan, bool end) {
    Channel* ch = findChannel(chan);
    if (ch && (!ch->s || ch->members.count(u))) {
        std::string names;
        for (std::map<User*, int>::iterator i = ch->members.begin(); i != ch->members.end(); ++i) {
            const std::string n = std::string((i->second & kOp) ? "@" : (i->second & kVoice) ? "+" : "") + i->first->nick;
            if (names.size() + n.size() > 400) {
                numeric(u, "353", std::vector<std::string>{ch->s ? "@" : "=", ch->name, names});
                names.clear();
            }
            names += (names.empty() ? "" : " ") + n;
        }
        numeric(u, "353", std::vector<std::string>{ch->s ? "@" : "=", ch->name, names});
    }
    if (end) numeric(u, "366", std::vector<std::string>{ch ? ch->name : chan, "End of /NAMES list"});
}

void Server::cmdList(User* u, const Message& m) {
    numeric(u, "321", std::vector<std::string>{"Channel", "Users  Name"});
    std::set<std::string> want;
    if (!m.params.empty()) {
        std::vector<std::string> l = split(m.param(0), ',');
        for (std::size_t i = 0; i < l.size(); ++i) want.insert(lower(l[i]));
    }
    for (std::map<std::string, std::unique_ptr<Channel> >::iterator i = chans_.begin(); i != chans_.end(); ++i) {
        Channel* ch = i->second.get();
        if (!want.empty() && !want.count(i->first)) continue;
        if (ch->s && !ch->members.count(u)) continue;
        numeric(u, "322", std::vector<std::string>{ch->name, std::to_string(ch->members.size()), ch->topic});
    }
    numeric(u, "323", "End of /LIST");
}

void Server::cmdWho(User* u, const Message& m) {
    const std::string mask = m.param(0);
    if (Channel* ch = findChannel(mask)) {
        if (!ch->s || ch->members.count(u))
            for (std::map<User*, int>::iterator i = ch->members.begin(); i != ch->members.end(); ++i) {
                User* x = i->first;
                numeric(u, "352", std::vector<std::string>{ch->name, x->user, x->host, x->server, x->nick,
                                                           std::string(x->away.empty() ? "H" : "G") + ((i->second & kOp) ? "@" : (i->second & kVoice) ? "+" : ""),
                                                           "0 " + x->real});
            }
    } else if (User* x = findUser(mask)) {
        if (x->registered)
            numeric(u, "352", std::vector<std::string>{"*", x->user, x->host, x->server, x->nick, x->away.empty() ? "H" : "G", "0 " + x->real});
    }
    numeric(u, "315", std::vector<std::string>{mask.empty() ? "*" : mask, "End of /WHO list"});
}

void Server::cmdWhois(User* u, const Message& m) {
    const std::string nick = m.param(m.params.size() > 1 ? 1 : 0);
    User* x = findUser(nick);
    if (!x || !x->registered) {
        numeric(u, "401", std::vector<std::string>{nick, "No such nick/channel"});
        return numeric(u, "318", std::vector<std::string>{nick, "End of /WHOIS list"});
    }
    numeric(u, "311", std::vector<std::string>{x->nick, x->user, x->host, "*", x->real});
    std::string chans;
    for (std::set<std::string>::iterator c = x->chans.begin(); c != x->chans.end(); ++c)
        if (Channel* ch = findChannel(*c)) {
            if (ch->s && !ch->members.count(u)) continue;
            const int f = ch->members[x];
            chans += (chans.empty() ? "" : " ") + std::string((f & kOp) ? "@" : (f & kVoice) ? "+" : "") + ch->name;
        }
    if (!chans.empty()) numeric(u, "319", std::vector<std::string>{x->nick, chans});
    numeric(u, "312", std::vector<std::string>{x->nick, x->server, x->link ? "via peer " + x->link->peer : x->via});
    if (!x->away.empty()) numeric(u, "301", std::vector<std::string>{x->nick, x->away});
    if (x->conn)
        numeric(u, "317", std::vector<std::string>{x->nick, std::to_string((nowMs() - x->lastActive) / 1000), std::to_string(x->signonWall), "seconds idle, signon time"});
    numeric(u, "318", std::vector<std::string>{x->nick, "End of /WHOIS list"});
}

void Server::cmdMode(User* u, const Message& m) {
    if (m.params.empty()) return numeric(u, "461", std::vector<std::string>{"MODE", "Not enough parameters"});
    const std::string target = m.param(0);
    if (target[0] != '#' && target[0] != '&') {
        if (lower(target) != lower(u->nick)) return numeric(u, "502", "Can't change mode for other users");
        if (m.params.size() > 1) {
            const std::string ms = m.param(1);
            bool add = true;
            for (std::size_t i = 0; i < ms.size(); ++i) {
                if (ms[i] == '+' || ms[i] == '-') add = ms[i] == '+';
                else if (ms[i] == 'i') u->invisible = add;
            }
            sendTo(u->conn, ":" + prefixOf(u) + " MODE " + u->nick + " :" + (u->invisible ? "+i" : "-i"));
            return;
        }
        return numeric(u, "221", u->invisible ? "+i" : "+");
    }
    Channel* ch = findChannel(target);
    if (!ch) return numeric(u, "403", std::vector<std::string>{target, "No such channel"});
    std::map<User*, int>::iterator me = ch->members.find(u);
    if (m.params.size() < 2) {
        numeric(u, "324", std::vector<std::string>{ch->name, ch->modes(me != ch->members.end())});
        return numeric(u, "329", std::vector<std::string>{ch->name, std::to_string(ch->created)});
    }
    const std::string ms = m.param(1);
    if (ms == "b" || ms == "+b") return numeric(u, "368", std::vector<std::string>{ch->name, "End of channel ban list"});
    if (ms == "e" || ms == "+e") return numeric(u, "349", std::vector<std::string>{ch->name, "End of channel exception list"});
    if (ms == "I" || ms == "+I") return numeric(u, "347", std::vector<std::string>{ch->name, "End of channel invite list"});
    if (me == ch->members.end() || !(me->second & kOp)) return numeric(u, "482", std::vector<std::string>{ch->name, "You're not channel operator"});
    bool add = true;
    std::size_t arg = 2;
    std::string applied, flagsOnly, args;
    char lastSign = 0, lastFlagSign = 0;
    for (std::size_t i = 0; i < ms.size(); ++i) {
        const char c = ms[i];
        if (c == '+' || c == '-') {
            add = c == '+';
            continue;
        }
        const char sign = add ? '+' : '-';
        bool ok = true, flag = false;
        switch (c) {
            case 't': ch->t = add; flag = true; break;
            case 'n': ch->n = add; flag = true; break;
            case 'm': ch->m = add; flag = true; break;
            case 's': ch->s = add; flag = true; break;
            case 'k':
                if (add) {
                    if (arg >= m.params.size()) { ok = false; break; }
                    ch->key = m.param(arg++);
                    args += " " + ch->key;
                } else {
                    ch->key.clear();
                    if (arg < m.params.size()) ++arg;
                }
                break;
            case 'o':
            case 'v': {
                if (arg >= m.params.size()) { ok = false; break; }
                User* x = findUser(m.param(arg++));
                std::map<User*, int>::iterator mm = x ? ch->members.find(x) : ch->members.end();
                if (mm == ch->members.end()) {
                    numeric(u, "441", std::vector<std::string>{x ? x->nick : m.param(arg - 1), ch->name, "They aren't on that channel"});
                    ok = false;
                    break;
                }
                const int bit = c == 'o' ? kOp : kVoice;
                mm->second = add ? (mm->second | bit) : (mm->second & ~bit);
                args += " " + x->nick;
                break;
            }
            default:
                numeric(u, "472", std::vector<std::string>{std::string(1, c), "is unknown mode char to me"});
                ok = false;
        }
        if (!ok) continue;
        if (sign != lastSign) applied += sign;
        lastSign = sign;
        applied += c;
        if (flag || c == 'k') {
            if (sign != lastFlagSign) flagsOnly += sign;
            lastFlagSign = sign;
            flagsOnly += c;
        }
    }
    if (applied.empty()) return;
    toChannel(ch, ":" + prefixOf(u) + " MODE " + ch->name + " " + applied + args, 0);
    // channel flags (not o / v: operators are per server) go to the links
    if (!flagsOnly.empty()) {
        const std::string name = ch->name, flags = flagsOnly + (ch->key.empty() || flagsOnly.find('k') == std::string::npos || flagsOnly.find("-k") != std::string::npos ? std::string() : " " + ch->key);
        toLinks("CMODE", [this, u, name, flags](LinkConn* l) { return "CMODE " + nameOn(u, l) + " " + name + " " + flags; }, 0);
    }
    event("[" + ch->name + "] *** " + u->nick + " sets mode " + applied + args);
}

void Server::cmdKick(User* u, const Message& m) {
    if (m.params.size() < 2) return numeric(u, "461", std::vector<std::string>{"KICK", "Not enough parameters"});
    Channel* ch = findChannel(m.param(0));
    if (!ch) return numeric(u, "403", std::vector<std::string>{m.param(0), "No such channel"});
    std::map<User*, int>::iterator me = ch->members.find(u);
    if (me == ch->members.end() || !(me->second & kOp)) return numeric(u, "482", std::vector<std::string>{ch->name, "You're not channel operator"});
    User* x = findUser(m.param(1));
    if (!x || !ch->members.count(x)) return numeric(u, "441", std::vector<std::string>{m.param(1), ch->name, "They aren't on that channel"});
    part(x, ch, m.params.size() > 2 ? m.param(2) : u->nick, 0, "KICK", u);
}

// ---------------------------------------------------------------- server links

void Server::acceptLink(StreamPtr s, const std::string& peer) {
    std::unique_ptr<LinkConn> l(new LinkConn);
    l->stream = s;
    l->peer = peer;
    LinkConn* raw = l.get();
    links_[raw] = std::move(l);
    s->service = "irc-link";
    std::shared_ptr<bool> alive = alive_;
    s->onData = [this, alive, raw](const std::uint8_t* d, std::size_t n) {
        if (!*alive || !links_.count(raw)) return;
        std::vector<std::string> got;
        raw->lines.feed(reinterpret_cast<const char*>(d), n, [&got](const std::string& x) { got.push_back(x); });
        for (std::size_t i = 0; i < got.size() && links_.count(raw) && !raw->closed; ++i) linkInput(raw, got[i]);
    };
    s->onClose = [this, alive, raw](const std::string& why) {
        if (*alive) loop_.post([this, alive, raw, why]() {
            if (*alive && links_.count(raw)) linkDown(raw, why);
        });
    };
    log::info("irc", "server link with peer " + peer);
    burst(raw);
}

void Server::linkSend(LinkConn* l, const std::string& line) {
    if (l->closed) return;
    l->stream->send(line + "\r\n");
}

void Server::toLinks(const std::string&, const std::function<std::string(LinkConn*)>& make, LinkConn* except) {
    for (std::map<LinkConn*, std::unique_ptr<LinkConn> >::iterator i = links_.begin(); i != links_.end(); ++i)
        if (i->first != except && !i->first->closed) linkSend(i->first, make(i->first));
}

std::string Server::nameOn(const User* u, const LinkConn* l) const { return u->link == l ? u->remoteNick : u->nick; }

Server::User* Server::fromLink(LinkConn* l, const std::string& name) const {
    std::map<std::string, User*>::const_iterator i = l->users.find(lower(name));
    if (i != l->users.end()) return i->second;
    User* u = findUser(name);
    return u && u->link != l && u->registered ? u : 0;
}

Server::User* Server::ours(LinkConn* l, const std::string& name) const {
    User* u = findUser(name);
    return u && u->link != l && u->registered ? u : 0;
}

bool Server::channelHasLinkMembers(Channel* ch, LinkConn* l) const {
    for (std::map<User*, int>::const_iterator i = ch->members.begin(); i != ch->members.end(); ++i)
        if (i->first->link == l) return true;
    return false;
}

void Server::burst(LinkConn* l) {
    linkSend(l, "SERVER " + cfg_.serverName + " :" + cfg_.description);
    for (std::map<User*, std::unique_ptr<User> >::iterator i = users_.begin(); i != users_.end(); ++i) {
        User* u = i->first;
        if (!u->registered || u->link == l) continue;
        linkSend(l, "UNICK " + u->nick + " " + u->user + " " + u->host + " " + u->server + " :" + u->real);
        if (!u->away.empty()) linkSend(l, "AWAY " + u->nick + " :" + u->away);
    }
    for (std::map<std::string, std::unique_ptr<Channel> >::iterator i = chans_.begin(); i != chans_.end(); ++i) {
        Channel* ch = i->second.get();
        for (std::map<User*, int>::iterator k = ch->members.begin(); k != ch->members.end(); ++k)
            if (k->first->link != l && k->first->registered) linkSend(l, "JOIN " + k->first->nick + " " + ch->name);
        if (!ch->topic.empty()) linkSend(l, "TOPIC * " + ch->name + " :" + ch->topic);
    }
    linkSend(l, "EOB");
}

void Server::linkDown(LinkConn* l, const std::string& why) {
    l->closed = true;
    std::vector<User*> gone;
    for (std::map<std::string, User*>::iterator i = l->users.begin(); i != l->users.end(); ++i) gone.push_back(i->second);
    for (std::size_t i = 0; i < gone.size(); ++i) quit(gone[i], cfg_.serverName + " " + (l->server.empty() ? l->peer : l->server), l);
    log::warn("irc", "server link with peer " + l->peer + " down: " + why);
    event("*** link to " + (l->server.empty() ? l->peer : l->server) + " lost (" + why + ")");
    l->stream->onData = std::function<void(const std::uint8_t*, std::size_t)>();
    l->stream->onClose = std::function<void(const std::string&)>();
    l->stream->close();
    links_.erase(l);
}

void Server::linkInput(LinkConn* l, const std::string& line) {
    Message m;
    if (trim(line).empty() || !Message::parse(line, m)) return;
    const std::string& c = m.command;
    if (c == "SERVER") {
        l->server = m.param(0);
        log::info("irc", "linked with server " + l->server + " (peer " + l->peer + ")");
        event("*** linked with " + l->server + " (peer " + l->peer + ")");
        return;
    }
    if (c == "EOB" || c == "PING" || c == "PONG") return;
    if (c == "UNICK") {
        if (m.params.size() < 5 || l->users.count(lower(m.param(0)))) return;
        std::unique_ptr<User> nu(new User);
        User* u = nu.get();
        u->remoteNick = m.param(0);
        std::string nick = m.param(0);
        for (int k = 1; findUser(nick); ++k) nick = m.param(0) + "|" + std::to_string(k);  // (taken here)
        u->nick = nick;
        u->user = m.param(1);
        u->host = m.param(2);
        u->server = m.param(3);
        u->real = m.param(4);
        u->link = l;
        u->registered = true;
        u->via = "peer " + l->peer;
        users_[u] = std::move(nu);
        nicks_[lower(nick)] = u;
        l->users[lower(u->remoteNick)] = u;
        toLinks("UNICK", [u](LinkConn*) { return "UNICK " + u->nick + " " + u->user + " " + u->host + " " + u->server + " :" + u->real; }, l);
        event("*** " + nick + " is on " + u->server + " (via peer " + l->peer + ")");
        return;
    }
    User* u = fromLink(l, m.param(0));
    if (c == "TOPIC" && m.param(0) == "*") {
        if (Channel* ch = makeChannel(m.param(1))) setTopic(0, ch, m.param(2), l);
        return;
    }
    if (!u || u->link != l) return;  // (only a link's own users act through it)
    if (c == "QUIT") return quit(u, m.param(1), l);
    if (c == "NICK") {
        const std::string to = m.param(1);
        if (!validNick(to) && static_cast<int>(to.size()) > cfg_.nickLen + 8) return;
        l->users.erase(lower(u->remoteNick));
        u->remoteNick = to;
        l->users[lower(to)] = u;
        std::string nick = to;
        User* other = findUser(nick);
        for (int k = 1; other && other != u; ++k) {
            nick = to + "|" + std::to_string(k);
            other = findUser(nick);
        }
        if (nick != u->nick) rename(u, nick, l);
        return;
    }
    if (c == "JOIN") {
        if (!validChannel(m.param(1))) return;
        Channel* ch = makeChannel(m.param(1));
        if (!ch->members.count(u)) join(u, ch, l);
        return;
    }
    if (c == "PART") {
        Channel* ch = findChannel(m.param(1));
        if (ch && ch->members.count(u)) part(u, ch, m.param(2), l);
        return;
    }
    if (c == "KICK") {
        Channel* ch = findChannel(m.param(1));
        // (the victim: one of the link's users, or one of ours, by our name)
        std::map<std::string, User*>::iterator lv = l->users.find(lower(m.param(2)));
        User* victim = lv != l->users.end() && ch && ch->members.count(lv->second) ? lv->second : ours(l, m.param(2));
        if (ch && victim && ch->members.count(victim)) part(victim, ch, m.param(3), l, "KICK", u);
        return;
    }
    if (c == "PRIVMSG" || c == "NOTICE") {
        const std::string target = m.param(1);
        if (!target.empty() && (target[0] == '#' || target[0] == '&')) return deliver(u, c, target, m.param(2), l);
        User* to = ours(l, target);  // (a link never names its own users as targets)
        if (to) deliver(u, c, to->nick, m.param(2), l);
        return;
    }
    if (c == "TOPIC") {
        Channel* ch = makeChannel(m.param(1));
        setTopic(u, ch, m.param(2), l);
        return;
    }
    if (c == "CMODE") {
        Channel* ch = findChannel(m.param(1));
        if (!ch) return;
        const std::string ms = m.param(2);
        bool add = true;
        std::size_t arg = 3;
        for (std::size_t i = 0; i < ms.size(); ++i) {
            const char x = ms[i];
            if (x == '+' || x == '-') add = x == '+';
            else if (x == 't') ch->t = add;
            else if (x == 'n') ch->n = add;
            else if (x == 'm') ch->m = add;
            else if (x == 's') ch->s = add;
            else if (x == 'k') ch->key = add ? m.param(arg++) : std::string();
        }
        std::string rest = ms;
        for (std::size_t k = 3; k < m.params.size(); ++k) rest += " " + m.params[k];
        toChannel(ch, ":" + prefixOf(u) + " MODE " + ch->name + " " + rest, 0);
        const std::string name = ch->name;
        toLinks("CMODE", [this, u, name, rest](LinkConn* x) { return "CMODE " + nameOn(u, x) + " " + name + " " + rest; }, l);
        return;
    }
    if (c == "AWAY") {
        u->away = m.param(1);
        const std::string away = u->away;
        toLinks("AWAY", [this, u, away](LinkConn* x) { return "AWAY " + nameOn(u, x) + " :" + away; }, l);
        return;
    }
}

// ---------------------------------------------------------------- views

std::vector<Server::ChannelView> Server::channels() const {
    std::vector<ChannelView> v;
    for (std::map<std::string, std::unique_ptr<Channel> >::const_iterator i = chans_.begin(); i != chans_.end(); ++i) {
        ChannelView c;
        c.name = i->second->name;
        c.topic = i->second->topic;
        c.modes = i->second->modes(false);
        for (std::map<User*, int>::const_iterator k = i->second->members.begin(); k != i->second->members.end(); ++k)
            c.members.push_back(std::string((k->second & kOp) ? "@" : (k->second & kVoice) ? "+" : "") + k->first->nick);
        v.push_back(c);
    }
    return v;
}

std::vector<Server::UserView> Server::users() const {
    std::vector<UserView> v;
    for (std::map<User*, std::unique_ptr<User> >::const_iterator i = users_.begin(); i != users_.end(); ++i) {
        const User* u = i->first;
        if (!u->registered) continue;
        UserView x;
        x.nick = u->nick;
        x.user = u->user;
        x.host = u->host;
        x.server = u->server;
        x.via = u->via;
        x.mode = u->link ? "remote" : u->chat ? "chat" : "irc";
        x.away = u->away;
        x.idle = static_cast<int>((nowMs() - u->lastActive) / 1000);
        std::vector<std::string> cs(u->chans.begin(), u->chans.end());
        x.channels = axn::join(cs, " ");
        v.push_back(x);
    }
    return v;
}

std::vector<Server::LinkView> Server::links() const {
    std::vector<LinkView> v;
    for (std::map<LinkConn*, std::unique_ptr<LinkConn> >::const_iterator i = links_.begin(); i != links_.end(); ++i) {
        LinkView x;
        x.peer = i->first->peer;
        x.server = i->first->server;
        x.state = i->first->closed ? "closed" : i->first->server.empty() ? "linking" : "linked";
        x.users = static_cast<int>(i->first->users.size());
        v.push_back(x);
    }
    return v;
}

}  // namespace irc
}  // namespace axn
