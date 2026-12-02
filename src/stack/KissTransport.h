// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/stack/KissTransport.h
//  Layer:  Stack (KISS transports)
//
//  What this file does
//  -------------------
//  AX.25 connected mode and UI frames over a KISS TNC, using AX25Toolkit
//  (ax25::Kiss, ax25::Router, ax25::Connection), on the Loop:
//    - kiss-tcp: a KISS TCP port (SpeedX `speedx run` on 127.0.0.1:8001,
//      Direwolf on 8001, VARA's KISS port, AX25Net's own `hub`);
//    - kiss-serial: a serial port or pseudo-terminal (termios, any baud:
//      a hardware TNC, SpeedX's /tmp/speedx-kiss, a Bluetooth bridge);
//    - kiss-mem: a named in-process channel (tests, demos), with optional
//      frame loss.
//  Many sessions at once (AX25Toolkit's Router multiplexes them by
//  address); each is an Ax25Stream.  The transport reconnects by itself
//  every `retry` seconds while the TNC is away.
// ============================================================================
#ifndef AXN_STACK_KISSTRANSPORT_H
#define AXN_STACK_KISSTRANSPORT_H

#include <memory>
#include <string>
#include <vector>

#include "core/Loop.h"
#include "stack/Transport.h"

namespace axn {

struct KissParams {
    enum Mode { Tcp, Serial, Memory };
    Mode mode;
    std::string host;      // Tcp
    int port;              // Tcp
    std::string device;    // Serial
    int baud;              // Serial
    std::string channel;   // Memory
    double loss;           // Memory: fraction of frames lost (0..1)
    int kissPort;          // KISS port 0-15
    // AX.25
    int mtu, window, t1, t2, t3, n2;
    int txdelay;           // ms (sent to the TNC; also the turnaround wait after hearing a frame)
    int persist, slottime; // KISS P (0-255), slot time ms
    int linkBaud;          // the radio's bit rate (T1 grows with window x mtu / baud)
    std::vector<ax25::Addr> digis;
    int retry;             // seconds between reconnects
    KissParams()
        : mode(Tcp), host("127.0.0.1"), port(8001), baud(9600), loss(0), kissPort(0), mtu(128), window(3), t1(3000), t2(200), t3(60000), n2(10),
          txdelay(300), persist(63), slottime(100), linkBaud(1200), retry(5) {}
};

class Ax25Stream;

class KissTransport : public Transport {
public:
    KissTransport(Loop& loop, const std::string& name, const KissParams& p);
    ~KissTransport();

    std::string type() const;
    std::string endpoint() const;
    bool up() const { return up_; }
    std::string status() const { return status_; }
    void start();
    void stop();
    void setLocals(const ax25::Addr& mycall, const std::vector<ax25::Addr>& aliases);
    StreamPtr connect(const ax25::Addr& remote, const ax25::Addr& local, std::string& error);
    bool canUi() const { return true; }
    bool sendUi(const ax25::Addr& dest, std::uint8_t pid, const std::vector<std::uint8_t>& info, std::string& error);
    int sessions() const;
    const KissParams& params() const { return p_; }

    struct MemChannel;  // (an in-memory channel's members)

private:
    friend class Ax25Stream;
    KissTransport(const KissTransport&);
    KissTransport& operator=(const KissTransport&);

    void open();
    void opened();              // the fd (or channel) is ready: make the router
    void down(const std::string& why);
    void scheduleRetry();
    void pollRouter();
    void retire(ax25::Connection* c, bool graceful);
    void reapRetired();
    ax25::Config routerConfig() const;
    void memDeliver(const std::vector<std::uint8_t>& frame);

    Loop& loop_;
    KissParams p_;
    ax25::Addr mycall_;
    std::vector<ax25::Addr> aliases_;
    ax25::Kiss kiss_;
    std::unique_ptr<ax25::Router> router_;
    std::vector<std::weak_ptr<Ax25Stream> > streams_;
    struct Retired {
        ax25::Connection* conn;
        Ms until;
    };
    std::vector<Retired> retired_;
    bool started_, up_;
    std::string status_;
    int fd_, ioWatch_, tickTimer_, retryTimer_;
    bool connecting_;
    MemChannel* mem_;
    std::shared_ptr<bool> alive_;
    unsigned lossState_;
};

}  // namespace axn

#endif
