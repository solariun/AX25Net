// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/ip/IpRouter.h
//  Layer:  IP over AX.25 (optional, privileged)
//
//  What this file does
//  -------------------
//  IPv4 over AX.25 in datagram mode (RFC 1226 style, as Linux's ax25 and
//  JNOS do): each IP packet is the information field of a UI frame with
//  PID 0xCC, sent to the callsign a static route names; UI frames with PID
//  0xCC addressed to us become packets again.
//    - PacketDevice: where packets come from and go to.  TunDevice is the
//      kernel's: Linux /dev/net/tun (IFF_TUN, no packet info), macOS utun
//      (a PF_SYSTEM control socket; 4-byte address family before each
//      packet).  Opening one needs root (or CAP_NET_ADMIN).  Tests use a
//      socket pair instead.
//    - Routes: "44.0.0.2/32=W1AW, 44.1.0.0/16=W1AW-5@radio" (longest
//      prefix wins; @transport picks the KISS transport, default `via`).
//  No ARP (PID 0xCD) and no VC mode: routes are static (spec.md P4).
// ============================================================================
#ifndef AXN_IP_IPROUTER_H
#define AXN_IP_IPROUTER_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "stack/Stack.h"

namespace axn {

class PacketDevice {
public:
    virtual ~PacketDevice() {}
    virtual int fd() const = 0;
    virtual std::string name() const = 0;
    virtual bool read(std::vector<std::uint8_t>& packet) = 0;   // one IPv4 packet (false: none now)
    virtual bool write(const std::uint8_t* p, std::size_t n) = 0;
};

class TunDevice : public PacketDevice {
public:
    // name: Linux "ax0" (any); macOS "" or "utunN".
    static std::unique_ptr<TunDevice> open(const std::string& name, std::string& error);
    ~TunDevice();
    int fd() const { return fd_; }
    std::string name() const { return name_; }
    bool read(std::vector<std::uint8_t>& packet);
    bool write(const std::uint8_t* p, std::size_t n);

private:
    TunDevice(int fd, const std::string& name, bool afHeader) : fd_(fd), name_(name), afHeader_(afHeader) {}
    int fd_;
    std::string name_;
    bool afHeader_;  // macOS utun
};

// A device on one end of a datagram socket pair (tests).
class PairDevice : public PacketDevice {
public:
    explicit PairDevice(int fd) : fd_(fd) {}
    ~PairDevice();
    int fd() const { return fd_; }
    std::string name() const { return "pair"; }
    bool read(std::vector<std::uint8_t>& packet);
    bool write(const std::uint8_t* p, std::size_t n);

private:
    int fd_;
};

struct IpRoute {
    std::uint32_t net, mask;
    std::string call, via;
};

bool parseIp(const std::string& s, std::uint32_t& ip);
std::string ipString(std::uint32_t ip);
bool parseRoutes(const std::string& text, std::vector<IpRoute>& out, std::string& error);

class IpRouter {
public:
    IpRouter(Stack& stack, std::unique_ptr<PacketDevice> dev, const std::vector<IpRoute>& routes, const std::string& via, int mtu);
    ~IpRouter();
    void start();
    // Runs `ip` / `ifconfig` to give the interface its address (root).
    static bool configure(const std::string& ifname, const std::string& address, const std::string& netmask, int mtu, std::string& error);
    const IpRoute* route(std::uint32_t dst) const;
    std::uint64_t packetsOut() const { return out_; }
    std::uint64_t packetsIn() const { return in_; }
    std::uint64_t dropped() const { return dropped_; }
    std::string deviceName() const { return dev_ ? dev_->name() : std::string(); }

private:
    void readDevice();
    Stack& stack_;
    std::unique_ptr<PacketDevice> dev_;
    std::vector<IpRoute> routes_;
    std::string via_;
    int mtu_, watch_, uiHandler_;
    std::uint64_t out_, in_, dropped_;
};

}  // namespace axn

#endif
