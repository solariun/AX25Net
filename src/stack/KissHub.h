// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/stack/KissHub.h
//  Layer:  Stack (a pretend radio channel)
//
//  What this file does
//  -------------------
//  A KISS-over-TCP server that behaves like one shared radio channel: every
//  data frame a client sends reaches every other client, unchanged (KISS
//  commands such as TXDELAY are swallowed).  Two or more AX25Net stacks (or
//  any KISS programs) on one hub talk as if on the air — `ax25net hub`,
//  and the tests with two processes.
// ============================================================================
#ifndef AXN_STACK_KISSHUB_H
#define AXN_STACK_KISSHUB_H

#include <map>
#include <memory>

#include "ax25lib.hpp"
#include "core/Net.h"

namespace axn {

class KissHub {
public:
    explicit KissHub(Loop& loop);
    ~KissHub();
    bool listen(const std::string& host, int port, std::string& error);
    int port() const { return listener_.port(); }
    int clients() const { return static_cast<int>(clients_.size()); }
    std::uint64_t frames() const { return frames_; }

private:
    struct Client {
        std::unique_ptr<Socket> socket;
        ax25::kiss::Decoder decoder;
    };
    Loop& loop_;
    Listener listener_;
    std::map<Client*, std::unique_ptr<Client> > clients_;
    std::uint64_t frames_;
    std::shared_ptr<bool> alive_;
};

}  // namespace axn

#endif
