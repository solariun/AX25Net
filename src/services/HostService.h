// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/services/HostService.h
//  Layer:  Services (the local host API)
//
//  What this file does
//  -------------------
//  The local TCP service (default 127.0.0.1:8100) through which other
//  programs use the stack: a line-command protocol (docs/PROTOCOLS.md §1),
//  each connection starting in command mode:
//      CONNECT <CALL[-SSID]> [VIA <transport>]   a session to a station
//      OPEN <peer> <service>                     a channel on a peer link
//      LISTEN <SSID>                             wait for one station to call
//      UI <transport|*> <DEST> <text>            send a UI frame
//      MONITOR ON|OFF   STATUS   MYCALL   HELP   QUIT
//  Answers: "OK ..." or "ERR ...".  After "OK CONNECTED <CALL> <via>" the
//  connection is the session's byte stream, both ways, until either side
//  closes (the other is then closed too).
// ============================================================================
#ifndef AXN_SERVICES_HOSTSERVICE_H
#define AXN_SERVICES_HOSTSERVICE_H

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/Net.h"
#include "core/Text.h"
#include "services/PeerLink.h"
#include "services/Pipe.h"
#include "stack/Stack.h"

namespace axn {

class HostService {
public:
    HostService(Stack& stack, PeerLinks* peers, int maxClients);
    ~HostService();
    bool listen(const std::string& host, int port, std::string& error);
    int port() const { return listener_.port(); }
    int clients() const { return static_cast<int>(clients_.size()); }

private:
    struct Client;
    void command(Client* c, const std::string& line);
    void startPipe(Client* c, StreamPtr s);
    void drop(Client* c);
    void listenOn(Client* c, int ssid);

    Stack& stack_;
    PeerLinks* peers_;
    int max_;
    Listener listener_;
    std::map<Client*, std::unique_ptr<Client> > clients_;
    std::map<int, std::vector<Client*> > listening_;  // SSID -> clients waiting (first first)
    int uiHandler_, monHandler_;
    std::shared_ptr<bool> alive_;
};

}  // namespace axn

#endif
