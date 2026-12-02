// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/irc/Server.h
//  Layer:  IRC (the server)
//
//  What this file does
//  -------------------
//  An IRC server (the RFC 1459 / 2812 core) that people reach three ways:
//    - local TCP (any IRC client: irssi, WeeChat, HexChat ...);
//    - over the air: a station connects to the IRC SSID (N0CALL-6), or
//      types "C irc" at the node prompt, with a packet terminal ("chat
//      mode": its callsign is its nick, lines are said in the current
//      channel, /join /msg /nick ... are commands) or with an IRC client
//      speaking the protocol ("irc mode"; "auto" decides on the first line);
//    - linked servers: two stations' servers joined over a peer link relay
//      users, channels, messages and topics, so a channel spans stations
//      (docs/PROTOCOLS.md §4; the links must form a tree).
//  Commands: PASS NICK USER CAP PING PONG QUIT JOIN PART PRIVMSG NOTICE
//  TOPIC NAMES LIST WHO WHOIS WHOWAS MODE (channel t n m s k o v; user i)
//  KICK MOTD LUSERS VERSION TIME AWAY ISON USERHOST.
//  Everything it does can be watched (onEvent: the TUI's live view).
// ============================================================================
#ifndef AXN_IRC_SERVER_H
#define AXN_IRC_SERVER_H

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "core/Net.h"
#include "irc/Message.h"
#include "stack/Stream.h"

namespace axn {
namespace irc {

struct Config {
    std::string serverName, network, description, motd, password;
    std::vector<std::string> channels;  // made at start, kept when empty
    std::string defaultChannel;         // chat-mode users join it
    std::string axMode;                 // auto | irc | chat
    int maxUsers, maxChannels, nickLen, topicLen, pingSeconds;
    Config()
        : serverName("ax25net.local"), network("AX25Net"), description("AX25Net IRC over amateur radio"), defaultChannel("#ax25"), axMode("auto"), maxUsers(64),
          maxChannels(10), nickLen(16), topicLen(300), pingSeconds(120) {
        channels.push_back("#ax25");
    }
};

class Server {
public:
    Server(Loop& loop, const Config& cfg);
    ~Server();

    bool listen(const std::string& host, int port, std::string& error);
    int port() const { return listener_.port(); }
    void acceptStream(StreamPtr s);                          // a station (or a peer-link channel)
    void acceptLink(StreamPtr s, const std::string& peer);   // another AX25Net server
    const Config& config() const { return cfg_; }

    // ---- for the TUI and tests
    struct ChannelView {
        std::string name, topic, modes;
        std::vector<std::string> members;  // "@nick", "+nick", "nick"
    };
    struct UserView {
        std::string nick, user, host, server, via, channels, mode, away;
        int idle;  // seconds
    };
    struct LinkView {
        std::string peer, server, state;
        int users;
    };
    std::vector<ChannelView> channels() const;
    std::vector<UserView> users() const;
    std::vector<LinkView> links() const;
    int userCount() const;
    std::function<void(const std::string& line)> onEvent;

    struct Conn;
    struct User;
    struct Channel;
    struct LinkConn;

private:
    Server(const Server&);
    Server& operator=(const Server&);

    // connections
    Conn* addConn();
    void connInput(Conn* c, const std::string& line);
    void dropConn(Conn* c, const std::string& reason);
    void sendTo(Conn* c, const std::string& raw);
    void tick();

    // local commands
    void command(User* u, const Message& m);
    void chatInput(User* u, const std::string& line);
    void tryRegister(User* u);
    void welcome(User* u);
    void numeric(User* u, const std::string& code, const std::vector<std::string>& params);
    void numeric(User* u, const std::string& code, const std::string& text);
    void cmdNick(User* u, const Message& m);
    void cmdJoin(User* u, const Message& m);
    void cmdPart(User* u, const Message& m);
    void cmdMessage(User* u, const Message& m);
    void cmdTopic(User* u, const Message& m);
    void cmdNames(User* u, const std::string& chan, bool end = true);
    void cmdList(User* u, const Message& m);
    void cmdWho(User* u, const Message& m);
    void cmdWhois(User* u, const Message& m);
    void cmdMode(User* u, const Message& m);
    void cmdKick(User* u, const Message& m);
    void motd(User* u);
    void lusers(User* u);

    // the shared state (local and remote users alike)
    User* findUser(const std::string& nick) const;
    Channel* findChannel(const std::string& name) const;
    Channel* makeChannel(const std::string& name);
    bool validNick(const std::string& n) const;
    static bool validChannel(const std::string& n);
    std::string prefixOf(const User* u) const;
    void join(User* u, Channel* ch, LinkConn* from);
    void part(User* u, Channel* ch, const std::string& reason, LinkConn* from, const std::string& kind = "PART", User* by = 0);
    void quit(User* u, const std::string& reason, LinkConn* from);
    void rename(User* u, const std::string& nick, LinkConn* from);
    void deliver(User* from, const std::string& command, const std::string& target, const std::string& text, LinkConn* via);
    void setTopic(User* by, Channel* ch, const std::string& topic, LinkConn* via);
    void toChannel(Channel* ch, const std::string& raw, User* except);
    void forgetUser(User* u);
    void event(const std::string& line);

    // server links
    void linkInput(LinkConn* l, const std::string& line);
    void linkDown(LinkConn* l, const std::string& why);
    void linkSend(LinkConn* l, const std::string& line);
    void toLinks(const std::string& command, const std::function<std::string(LinkConn*)>& make, LinkConn* except);
    std::string nameOn(const User* u, const LinkConn* l) const;
    User* fromLink(LinkConn* l, const std::string& name) const;
    User* ours(LinkConn* l, const std::string& name) const;  // a user not from l, by our name
    void burst(LinkConn* l);
    bool channelHasLinkMembers(Channel* ch, LinkConn* l) const;

    Loop& loop_;
    Config cfg_;
    Listener listener_;
    std::map<Conn*, std::unique_ptr<Conn> > conns_;
    std::map<User*, std::unique_ptr<User> > users_;
    std::map<std::string, User*> nicks_;                     // lower-case nick -> user
    std::map<std::string, std::unique_ptr<Channel> > chans_; // lower-case name -> channel
    std::map<LinkConn*, std::unique_ptr<LinkConn> > links_;
    struct Gone {
        std::string nick, user, host, real;
    };
    std::vector<Gone> whowas_;
    long created_;
    int timer_;
    std::shared_ptr<bool> alive_;
};

}  // namespace irc
}  // namespace axn

#endif
