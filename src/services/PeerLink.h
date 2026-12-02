// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/services/PeerLink.h
//  Layer:  Services (peer-to-peer links)
//
//  What this file does
//  -------------------
//  Peer links: two AX25Net stations joined directly by ONE session
//  (AX.25 or VARA) that stays up (redialled when lost) and carries any
//  number of channels at once — each a Stream to a named service at the
//  other end (a gateway service, "irc", or "irc-link": the IRC servers'
//  relay).  So many TCP connections, chats and the IRC link share one
//  radio session.  Wire format (docs/PROTOCOLS.md §3), frames of
//      type:1  channel:2 (big-endian)  length:2  payload
//  'H' hello "AX25NET/1 <CALL> <peer-name>", 'O' open <service>,
//  'A' accepted, 'R' refused <reason>, 'D' data, 'C' close.  The dialling
//  side numbers its channels odd, the called side even.
// ============================================================================
#ifndef AXN_SERVICES_PEERLINK_H
#define AXN_SERVICES_PEERLINK_H

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "stack/Stack.h"

namespace axn {

struct PeerDef {
    std::string name;   // [peer.NAME]
    std::string call;   // the other station's link address (W1AW-1)
    std::string via;    // transport ("" = first up)
    bool dial;          // we call it (else we wait for its call)
    int retry;          // seconds between dials
    bool irc;           // relay IRC over it
    PeerDef() : dial(true), retry(30), irc(true) {}
};

class ChannelStream;
class PeerLinks;

class Link {
public:
    enum State { Down, Dialing, Hello, Up };
    Link(PeerLinks& owner, const PeerDef& def);
    ~Link();
    const PeerDef& def() const { return def_; }
    State state() const { return state_; }
    static const char* stateName(State s);
    StreamPtr carrier() const { return carrier_; }
    bool initiator() const { return initiator_; }  // we dialled this link
    int channels() const;
    StreamPtr open(const std::string& service, std::string& error);

private:
    friend class PeerLinks;
    friend class ChannelStream;
    void attach(StreamPtr carrier, bool initiator);
    void dial();
    void lost(const std::string& why);
    void frame(char type, std::uint16_t chan, const std::string& payload);
    void sendFrame(char type, std::uint16_t chan, const std::uint8_t* d, std::size_t n);
    void sendFrame(char type, std::uint16_t chan, const std::string& s) { sendFrame(type, chan, reinterpret_cast<const std::uint8_t*>(s.data()), s.size()); }
    void input(const std::uint8_t* d, std::size_t n);

    PeerLinks& owner_;
    PeerDef def_;
    State state_;
    StreamPtr carrier_;
    bool initiator_;
    std::string rx_;
    std::uint16_t nextChan_;
    std::map<std::uint16_t, std::weak_ptr<ChannelStream> > chans_;
    int retryTimer_;
    std::shared_ptr<bool> alive_;
};

class PeerLinks {
public:
    PeerLinks(Stack& stack, int ssid, bool acceptUnknown);
    ~PeerLinks();
    bool add(const PeerDef& def, std::string& error);
    bool start(std::string& error);  // binds the link SSID, dials
    void stop();
    Link* link(const std::string& name);
    std::vector<Link*> links();
    // A channel to `service` at peer `name`.
    StreamPtr open(const std::string& peer, const std::string& service, std::string& error);
    int ssid() const { return ssid_; }

    std::function<void(Link& link)> onUp;    // hello exchanged
    std::function<void(Link& link)> onDown;

private:
    friend class Link;
    void incoming(StreamPtr s);
    Stack& stack_;
    int ssid_;
    bool acceptUnknown_, started_;
    std::vector<std::unique_ptr<Link> > links_;
};

}  // namespace axn

#endif
