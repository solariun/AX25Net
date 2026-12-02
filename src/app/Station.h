// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/app/Station.h
//  Layer:  Program (the station a configuration describes)
//
//  What this file does
//  -------------------
//  Builds and runs everything a Config says, on one Loop: the stack and its
//  transports, the peer links, the IRC server, the gateway services and
//  forwards, the node prompt, the host API and IP over AX.25.  The daemon
//  (`ax25net run`), the TUI and the tests all use it.  A part that cannot
//  start (a port in use, no root for IP) is a warning, not the end: the
//  rest runs.  Apply new settings by stopping and starting a new Station.
// ============================================================================
#ifndef AXN_APP_STATION_H
#define AXN_APP_STATION_H

#include <memory>
#include <string>
#include <vector>

#include "app/Config.h"
#include "ip/IpRouter.h"
#include "irc/Server.h"
#include "services/Gateway.h"
#include "services/HostService.h"
#include "services/Node.h"
#include "services/PeerLink.h"
#include "stack/Stack.h"

namespace axn {
namespace app {

class Station {
public:
    Station(Loop& loop, const Config& cfg);
    ~Station();
    // false only when nothing could start (no callsign); see warnings().
    bool start(std::string& error);
    void stop();

    const Config& config() const { return cfg_; }
    Stack& stack() { return *stack_; }
    irc::Server* irc() { return irc_.get(); }
    PeerLinks* peers() { return peers_.get(); }
    Gateway* gateway() { return gateway_.get(); }
    HostService* host() { return host_.get(); }
    IpRouter* ip() { return ip_.get(); }
    Node* node() { return node_.get(); }
    const std::vector<std::string>& warnings() const { return warnings_; }

private:
    void warn(const std::string& w);
    Loop& loop_;
    Config cfg_;
    std::unique_ptr<Stack> stack_;
    std::unique_ptr<PeerLinks> peers_;
    std::unique_ptr<irc::Server> irc_;
    std::unique_ptr<Gateway> gateway_;
    std::unique_ptr<Node> node_;
    std::unique_ptr<HostService> host_;
    std::unique_ptr<IpRouter> ip_;
    std::vector<std::string> warnings_;
    int monitorHandler_;
    bool started_;
};

}  // namespace app
}  // namespace axn

#endif
