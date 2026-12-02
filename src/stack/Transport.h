// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/stack/Transport.h
//  Layer:  Stack (transports)
//
//  What this file does
//  -------------------
//  Transport: one way to the air.  KISS (over TCP, a serial port or an
//  in-memory channel: KissTransport, AX.25 done here with AX25Toolkit) or
//  VARA (VaraTransport: VARA does its own ARQ, one session at a time).
//  A transport answers for the stack's local addresses (the callsign and
//  one SSID per service), opens Streams to other stations, hands incoming
//  ones to the stack, and (KISS only) sends and receives UI frames.  It
//  comes up by itself and retries while its TNC or modem is away.
// ============================================================================
#ifndef AXN_STACK_TRANSPORT_H
#define AXN_STACK_TRANSPORT_H

#include <functional>
#include <string>
#include <vector>

#include "ax25lib.hpp"
#include "stack/Stream.h"

namespace axn {

class Transport {
public:
    struct Stats {
        std::uint64_t framesIn, framesOut, bytesIn, bytesOut;
        Stats() : framesIn(0), framesOut(0), bytesIn(0), bytesOut(0) {}
    };

    explicit Transport(const std::string& name) : name_(name) {}
    virtual ~Transport() {}

    const std::string& name() const { return name_; }
    virtual std::string type() const = 0;      // "kiss-tcp", "vara" ...
    virtual std::string endpoint() const = 0;  // "127.0.0.1:8001", "/dev/ttyUSB0@9600"
    virtual bool up() const = 0;
    virtual std::string status() const = 0;    // "up", "connecting", "down: ..."
    virtual void start() = 0;
    virtual void stop() = 0;

    // The local addresses: mycall and the aliases (other SSIDs) it answers.
    virtual void setLocals(const ax25::Addr& mycall, const std::vector<ax25::Addr>& aliases) = 0;

    // A session to `remote` from `local`; null + error if it cannot start.
    virtual StreamPtr connect(const ax25::Addr& remote, const ax25::Addr& local, std::string& error) = 0;

    // Connectionless frames (KISS only).
    virtual bool canUi() const { return false; }
    virtual bool sendUi(const ax25::Addr&, std::uint8_t, const std::vector<std::uint8_t>&, std::string& error) {
        error = name_ + ": no UI frames on " + type();
        return false;
    }
    virtual int sessions() const = 0;
    const Stats& stats() const { return stats_; }

    // Set by the stack.
    std::function<void(StreamPtr)> onIncoming;                // a station connected to one of our addresses
    std::function<void(const ax25::Frame&)> onUi;             // every UI frame heard
    std::function<void(const std::string& line, bool tx)> onMonitor;  // every frame, as text

protected:
    std::string name_;
    Stats stats_;
};

}  // namespace axn

#endif
