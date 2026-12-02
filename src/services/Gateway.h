// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/services/Gateway.h
//  Layer:  Services (gateway: AX.25 <-> local TCP)
//
//  What this file does
//  -------------------
//  Both directions between the air and local TCP services:
//    - inbound services ([service.NAME]): a station that connects to our
//      SSID (N0CALL-7) — or opens the service by name from the node prompt
//      or a peer link — is joined to a local TCP service (a BBS on
//      127.0.0.1:6300, a shell gateway, a web server ...);
//    - outbound forwards ([forward.NAME]): a local TCP port (127.0.0.1:2323)
//      whose every connection is a session to a remote station's service
//      (W1AW-7, over AX.25 or VARA) or a channel to a service at a peer
//      (peer W1AW, service bbs).
// ============================================================================
#ifndef AXN_SERVICES_GATEWAY_H
#define AXN_SERVICES_GATEWAY_H

#include <memory>
#include <string>
#include <vector>

#include "core/Net.h"
#include "services/PeerLink.h"
#include "services/Pipe.h"
#include "stack/Stack.h"

namespace axn {

struct ServiceDef {
    std::string name;
    int ssid;               // -1: none (by name only)
    std::string host;       // local TCP target
    int port;
    std::string banner;     // sent to the station first ("" = none)
    std::string description;
    bool byName;            // the node prompt and peer links may open it by name
    ServiceDef() : ssid(-1), port(0), byName(true) {}
};

struct ForwardDef {
    std::string name;
    std::string host;       // where we listen
    int port;
    std::string remote;     // a station's service (W1AW-7) ...
    std::string via;        // ... on this transport ("" = first up)
    std::string peer;       // ... or a peer link,
    std::string service;    // and the service there
    ForwardDef() : port(0) {}
};

class Gateway {
public:
    Gateway(Stack& stack, PeerLinks* peers);
    ~Gateway();
    bool addService(const ServiceDef& d, std::string& error);
    bool addForward(const ForwardDef& d, std::string& error);
    int pipes() const { return static_cast<int>(pipes_.size()); }
    int forwardPort(const std::string& name) const;  // the port a forward listens on (tests: port 0)
    const std::vector<ServiceDef>& serviceDefs() const { return services_; }

private:
    void serve(const ServiceDef& d, StreamPtr s);
    void adopt(std::unique_ptr<Pipe> p);

    Stack& stack_;
    PeerLinks* peers_;
    std::vector<ServiceDef> services_;
    struct Fwd {
        ForwardDef def;
        std::unique_ptr<Listener> listener;
    };
    std::vector<std::unique_ptr<Fwd> > forwards_;
    std::vector<std::unique_ptr<Pipe> > pipes_;
    std::shared_ptr<bool> alive_;
};

}  // namespace axn

#endif
