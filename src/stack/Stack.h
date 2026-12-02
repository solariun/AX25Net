// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/stack/Stack.h
//  Layer:  Stack
//
//  What this file does
//  -------------------
//  The station: its callsign, its transports (any number, at once), and
//  its services.
//    - Addresses: a service binds an SSID of the station's callsign
//      (N0CALL-6 for IRC ...); every transport answers for all of them.
//      An incoming session goes to the service bound to the address the
//      other station called.
//    - Services also have names (bbs, irc, irc-link ...): the node prompt
//      and peer links open them by name.
//    - Outgoing sessions: connect(CALL, via) on a named transport, or on
//      the first one that is up.
//    - The session list (every Stream, open or closed in the last minute)
//      for the TUI and the host API's STATUS.
//    - UI frames and the frame monitor, from every KISS transport.
// ============================================================================
#ifndef AXN_STACK_STACK_H
#define AXN_STACK_STACK_H

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/Loop.h"
#include "stack/Transport.h"

namespace axn {

class Stack {
public:
    typedef std::function<void(StreamPtr)> Acceptor;

    explicit Stack(Loop& loop);
    ~Stack();

    Loop& loop() { return loop_; }

    void setCallsign(const std::string& call);
    const ax25::Addr& mycall() const { return mycall_; }
    ax25::Addr address(int ssid) const;  // mycall with this SSID

    // ---- transports (the stack owns them; started at once)
    void addTransport(std::unique_ptr<Transport> t);
    void removeTransport(const std::string& name);
    Transport* transport(const std::string& name);
    std::vector<Transport*> transports();
    void stopAll();

    // ---- services
    // Binds an SSID (0-15) of the callsign; false if taken.
    bool bind(int ssid, const std::string& service, Acceptor acceptor, std::string& error);
    void unbind(int ssid);
    // Names a service so the node prompt and peer links can open it.
    void name(const std::string& service, const std::string& description, Acceptor acceptor);
    void unname(const std::string& service);
    bool open(const std::string& service, StreamPtr stream);  // hands a stream to a named service
    bool hasService(const std::string& service) const;
    struct ServiceInfo {
        std::string name, description;
        int ssid;  // -1: by name only
    };
    std::vector<ServiceInfo> services() const;
    void setDefaultAcceptor(Acceptor a) { default_ = a; }  // the base callsign when nothing binds SSID 0

    // ---- sessions
    // "W1AW-7" on transport `via` ("" = the first up); from SSID `fromSsid`.
    StreamPtr connect(const std::string& remote, const std::string& via, std::string& error, int fromSsid = 0);
    // Adds a stream made elsewhere (peer-link channels) to the session list.
    void track(StreamPtr s);
    std::vector<StreamPtr> sessions();

    // ---- UI frames and the monitor
    bool sendUi(const std::string& via, const std::string& dest, std::uint8_t pid, const std::vector<std::uint8_t>& info, std::string& error);
    int onUi(std::function<void(Transport&, const ax25::Frame&)> f);
    int onMonitor(std::function<void(Transport&, const std::string&, bool tx)> f);
    void removeHandler(int id);

private:
    Stack(const Stack&);
    Stack& operator=(const Stack&);
    void updateLocals();
    void incoming(Transport& t, StreamPtr s);
    void sweep();

    Loop& loop_;
    ax25::Addr mycall_;
    std::vector<std::unique_ptr<Transport> > transports_;
    struct Bound {
        std::string service;
        Acceptor acceptor;
    };
    std::map<int, Bound> bound_;
    struct Named {
        std::string description;
        Acceptor acceptor;
    };
    std::map<std::string, Named> named_;
    Acceptor default_;
    std::vector<StreamPtr> sessions_;
    std::map<int, std::function<void(Transport&, const ax25::Frame&)> > uiHandlers_;
    std::map<int, std::function<void(Transport&, const std::string&, bool)> > monHandlers_;
    int nextHandler_, sweepTimer_;
};

}  // namespace axn

#endif
