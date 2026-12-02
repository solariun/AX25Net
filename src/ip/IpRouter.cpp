// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/ip/IpRouter.cpp
//  Layer:  IP over AX.25 (optional, privileged)
//
//  What this file does
//  -------------------
//  IpRouter.h.
// ============================================================================
#include "ip/IpRouter.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>

#if defined(__APPLE__)
#include <net/if_utun.h>
#include <sys/kern_control.h>
#include <sys/sys_domain.h>
#elif defined(__linux__)
#include <linux/if.h>
#include <linux/if_tun.h>
#endif

#include "core/Log.h"
#include "core/Net.h"
#include "core/Text.h"

namespace axn {

bool parseIp(const std::string& s, std::uint32_t& ip) {
    struct in_addr a;
    if (::inet_pton(AF_INET, trim(s).c_str(), &a) != 1) return false;
    ip = ntohl(a.s_addr);
    return true;
}

std::string ipString(std::uint32_t ip) {
    struct in_addr a;
    a.s_addr = htonl(ip);
    char b[32];
    ::inet_ntop(AF_INET, &a, b, sizeof b);
    return b;
}

bool parseRoutes(const std::string& text, std::vector<IpRoute>& out, std::string& error) {
    out.clear();
    std::vector<std::string> items = split(text, ',');
    for (std::size_t i = 0; i < items.size(); ++i) {
        const std::size_t eq = items[i].find('=');
        if (eq == std::string::npos) {
            error = "route \"" + items[i] + "\": NET/BITS=CALL[@transport]";
            return false;
        }
        std::string net = trim(items[i].substr(0, eq)), to = trim(items[i].substr(eq + 1));
        long bits = 32;
        const std::size_t sl = net.find('/');
        if (sl != std::string::npos) {
            if (!toInt(net.substr(sl + 1), bits) || bits < 0 || bits > 32) {
                error = "route \"" + items[i] + "\": bad prefix length";
                return false;
            }
            net = net.substr(0, sl);
        }
        IpRoute r;
        if (!parseIp(net, r.net)) {
            error = "route \"" + items[i] + "\": bad address";
            return false;
        }
        r.mask = bits == 0 ? 0u : static_cast<std::uint32_t>(0xFFFFFFFFu << (32 - bits));
        r.net &= r.mask;
        const std::size_t at = to.find('@');
        r.call = upper(trim(at == std::string::npos ? to : to.substr(0, at)));
        r.via = at == std::string::npos ? std::string() : trim(to.substr(at + 1));
        if (r.call.empty()) {
            error = "route \"" + items[i] + "\": no callsign";
            return false;
        }
        out.push_back(r);
    }
    return true;
}

// ---- TunDevice

std::unique_ptr<TunDevice> TunDevice::open(const std::string& name, std::string& error) {
#if defined(__APPLE__)
    int fd = ::socket(PF_SYSTEM, SOCK_DGRAM, SYSPROTO_CONTROL);
    if (fd < 0) {
        error = std::string("utun socket: ") + std::strerror(errno);
        return std::unique_ptr<TunDevice>();
    }
    struct ctl_info info;
    std::memset(&info, 0, sizeof info);
    std::strncpy(info.ctl_name, UTUN_CONTROL_NAME, sizeof info.ctl_name - 1);
    if (::ioctl(fd, CTLIOCGINFO, &info) < 0) {
        error = std::string("utun CTLIOCGINFO: ") + std::strerror(errno);
        ::close(fd);
        return std::unique_ptr<TunDevice>();
    }
    struct sockaddr_ctl sc;
    std::memset(&sc, 0, sizeof sc);
    sc.sc_len = sizeof sc;
    sc.sc_family = AF_SYSTEM;
    sc.ss_sysaddr = AF_SYS_CONTROL;
    sc.sc_id = info.ctl_id;
    long unit = 0;
    if (startsWith(name, "utun") && toInt(name.substr(4), unit)) sc.sc_unit = static_cast<std::uint32_t>(unit + 1);
    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&sc), sizeof sc) < 0) {
        error = std::string("utun connect (root needed): ") + std::strerror(errno);
        ::close(fd);
        return std::unique_ptr<TunDevice>();
    }
    char ifname[32] = {0};
    socklen_t len = sizeof ifname;
    ::getsockopt(fd, SYSPROTO_CONTROL, UTUN_OPT_IFNAME, ifname, &len);
    setNonBlocking(fd);
    return std::unique_ptr<TunDevice>(new TunDevice(fd, ifname, true));
#elif defined(__linux__)
    int fd = ::open("/dev/net/tun", O_RDWR);
    if (fd < 0) {
        error = std::string("/dev/net/tun: ") + std::strerror(errno);
        return std::unique_ptr<TunDevice>();
    }
    struct ifreq ifr;
    std::memset(&ifr, 0, sizeof ifr);
    ifr.ifr_flags = IFF_TUN | IFF_NO_PI;
    std::strncpy(ifr.ifr_name, name.empty() ? "ax%d" : name.c_str(), IFNAMSIZ - 1);
    if (::ioctl(fd, TUNSETIFF, &ifr) < 0) {
        error = std::string("TUNSETIFF (root or CAP_NET_ADMIN needed): ") + std::strerror(errno);
        ::close(fd);
        return std::unique_ptr<TunDevice>();
    }
    setNonBlocking(fd);
    return std::unique_ptr<TunDevice>(new TunDevice(fd, ifr.ifr_name, false));
#else
    (void)name;
    error = "no TUN device on this system";
    return std::unique_ptr<TunDevice>();
#endif
}

TunDevice::~TunDevice() {
    if (fd_ >= 0) ::close(fd_);
}

bool TunDevice::read(std::vector<std::uint8_t>& packet) {
    std::uint8_t buf[2048];
    ssize_t n = ::read(fd_, buf, sizeof buf);
    if (n <= 0) return false;
    const std::size_t skip = afHeader_ ? 4 : 0;
    if (static_cast<std::size_t>(n) <= skip) return false;
    packet.assign(buf + skip, buf + n);
    return true;
}

bool TunDevice::write(const std::uint8_t* p, std::size_t n) {
    if (afHeader_) {
        std::vector<std::uint8_t> b(4 + n);
        b[3] = AF_INET;
        std::memcpy(&b[4], p, n);
        return ::write(fd_, &b[0], b.size()) == static_cast<ssize_t>(b.size());
    }
    return ::write(fd_, p, n) == static_cast<ssize_t>(n);
}

// ---- PairDevice

PairDevice::~PairDevice() {
    if (fd_ >= 0) ::close(fd_);
}

bool PairDevice::read(std::vector<std::uint8_t>& packet) {
    std::uint8_t buf[2048];
    ssize_t n = ::recv(fd_, buf, sizeof buf, MSG_DONTWAIT);
    if (n <= 0) return false;
    packet.assign(buf, buf + n);
    return true;
}

bool PairDevice::write(const std::uint8_t* p, std::size_t n) { return ::send(fd_, p, n, 0) == static_cast<ssize_t>(n); }

// ---- IpRouter

IpRouter::IpRouter(Stack& stack, std::unique_ptr<PacketDevice> dev, const std::vector<IpRoute>& routes, const std::string& via, int mtu)
    : stack_(stack), dev_(std::move(dev)), routes_(routes), via_(via), mtu_(mtu), watch_(0), uiHandler_(0), out_(0), in_(0), dropped_(0) {}

IpRouter::~IpRouter() {
    if (watch_) stack_.loop().unwatch(watch_);
    if (uiHandler_) stack_.removeHandler(uiHandler_);
}

void IpRouter::start() {
    watch_ = stack_.loop().watch(dev_->fd(), POLLIN, [this](short) { readDevice(); });
    uiHandler_ = stack_.onUi([this](Transport&, const ax25::Frame& f) {
        if (f.pid != 0xCC || f.info.size() < 20) return;
        if (std::string(f.dest.call) != stack_.mycall().call) return;  // (any SSID of ours)
        if ((f.info[0] >> 4) != 4) return;
        ++in_;
        dev_->write(&f.info[0], f.info.size());
    });
    log::info("ip", "IP over AX.25 on " + dev_->name() + ", " + std::to_string(routes_.size()) + " routes");
}

const IpRoute* IpRouter::route(std::uint32_t dst) const {
    const IpRoute* best = 0;
    for (std::size_t i = 0; i < routes_.size(); ++i)
        if ((dst & routes_[i].mask) == routes_[i].net && (!best || routes_[i].mask > best->mask)) best = &routes_[i];
    return best;
}

void IpRouter::readDevice() {
    std::vector<std::uint8_t> p;
    for (int k = 0; k < 64 && dev_->read(p); ++k) {
        if (p.size() < 20 || (p[0] >> 4) != 4) continue;  // IPv4 only
        if (static_cast<int>(p.size()) > mtu_) {
            ++dropped_;
            continue;
        }
        const std::uint32_t dst = (static_cast<std::uint32_t>(p[16]) << 24) | (static_cast<std::uint32_t>(p[17]) << 16) | (static_cast<std::uint32_t>(p[18]) << 8) | p[19];
        const IpRoute* r = route(dst);
        if (!r) {
            ++dropped_;
            continue;
        }
        std::string err;
        if (stack_.sendUi(r->via.empty() ? via_ : r->via, r->call, 0xCC, p, err)) ++out_;
        else ++dropped_;
    }
}

bool IpRouter::configure(const std::string& ifname, const std::string& address, const std::string& netmask, int mtu, std::string& error) {
    std::uint32_t a = 0, m = 0;
    if (!parseIp(address, a) || !parseIp(netmask, m)) {
        error = "ip: bad address or netmask";
        return false;
    }
    for (std::size_t i = 0; i < ifname.size(); ++i)
        if (!std::isalnum(static_cast<unsigned char>(ifname[i]))) {
            error = "ip: bad interface name";
            return false;
        }
    int bits = 0;
    for (std::uint32_t x = m; x & 0x80000000u; x <<= 1) ++bits;
    std::string cmd;
#if defined(__APPLE__)
    // utun is point to point: the far end is the network's first address; then a route for the net
    cmd = "ifconfig " + ifname + " inet " + ipString(a) + " " + ipString((a & m) + 1 == a ? (a & m) + 2 : (a & m) + 1) + " netmask " + ipString(m) + " mtu " +
          std::to_string(mtu) + " up && route -q -n add -net " + ipString(a & m) + "/" + std::to_string(bits) + " -interface " + ifname;
#else
    cmd = "ip addr add " + ipString(a) + "/" + std::to_string(bits) + " dev " + ifname + " && ip link set " + ifname + " mtu " + std::to_string(mtu) + " up";
#endif
    if (std::system(cmd.c_str()) != 0) {
        error = "ip: \"" + cmd + "\" failed";
        return false;
    }
    log::info("ip", cmd);
    return true;
}

}  // namespace axn
