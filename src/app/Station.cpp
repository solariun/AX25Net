// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/app/Station.cpp
//  Layer:  Program (the station a configuration describes)
//
//  What this file does
//  -------------------
//  Station.h.
// ============================================================================
#include "app/Station.h"

#include "core/Log.h"
#include "core/Text.h"
#include "stack/KissTransport.h"
#include "stack/VaraTransport.h"

namespace axn {
namespace app {

Station::Station(Loop& loop, const Config& cfg) : loop_(loop), cfg_(cfg), monitorHandler_(0), started_(false) {}

Station::~Station() { stop(); }

void Station::warn(const std::string& w) {
    warnings_.push_back(w);
    log::warn("station", w);
}

bool Station::start(std::string& error) {
    if (started_) return true;
    warnings_.clear();
    const std::string call = upper(trim(cfg_.get("station", "callsign")));
    if (call.empty()) {
        error = "no callsign ([station] callsign)";
        return false;
    }
    log::setLevel(log::parseLevel(cfg_.get("station", "log_level")));
    if (!cfg_.get("station", "log_file").empty()) {
        std::string e;
        if (!log::openFile(cfg_.get("station", "log_file"), e)) warn(e);
    }
    stack_.reset(new Stack(loop_));
    stack_->setCallsign(call);
    started_ = true;
    if (cfg_.yes("station", "monitor"))
        monitorHandler_ = stack_->onMonitor([](Transport& t, const std::string& line, bool tx) { log::info(t.name(), std::string(tx ? "TX " : "RX ") + line); });

    // ---- transports
    std::vector<std::string> ts = cfg_.named("transport");
    for (std::size_t i = 0; i < ts.size(); ++i) {
        const std::string sec = "transport." + ts[i];
        if (!cfg_.yes(sec, "enabled")) continue;
        const std::string type = cfg_.get(sec, "type");
        if (type == "vara") {
            VaraParams p;
            p.host = cfg_.get(sec, "host");
            p.port = static_cast<int>(cfg_.num(sec, "port"));
            p.dataPort = static_cast<int>(cfg_.num(sec, "data_port"));
            p.bandwidth = cfg_.get(sec, "bandwidth");
            p.listen = cfg_.yes(sec, "vara_listen");
            p.connectTimeout = static_cast<int>(cfg_.num(sec, "connect_timeout"));
            p.retry = static_cast<int>(cfg_.num(sec, "retry"));
            p.init = split(cfg_.get(sec, "vara_init"), ';');
            stack_->addTransport(std::unique_ptr<Transport>(new VaraTransport(loop_, ts[i], p)));
            continue;
        }
        KissParams p;
        p.mode = type == "kiss-serial" ? KissParams::Serial : type == "kiss-mem" ? KissParams::Memory : KissParams::Tcp;
        p.host = cfg_.get(sec, "host");
        p.port = static_cast<int>(cfg_.num(sec, "port"));
        p.device = cfg_.get(sec, "device");
        p.baud = static_cast<int>(cfg_.num(sec, "baud"));
        p.channel = cfg_.get(sec, "channel");
        p.loss = static_cast<double>(cfg_.num(sec, "loss")) / 100.0;
        p.kissPort = static_cast<int>(cfg_.num(sec, "kiss_port"));
        p.mtu = static_cast<int>(cfg_.num(sec, "mtu"));
        p.window = static_cast<int>(cfg_.num(sec, "window"));
        p.t1 = static_cast<int>(cfg_.num(sec, "t1"));
        p.t2 = static_cast<int>(cfg_.num(sec, "t2"));
        p.t3 = static_cast<int>(cfg_.num(sec, "t3"));
        p.n2 = static_cast<int>(cfg_.num(sec, "n2"));
        p.txdelay = static_cast<int>(cfg_.num(sec, "txdelay"));
        p.persist = static_cast<int>(cfg_.num(sec, "persist"));
        p.slottime = static_cast<int>(cfg_.num(sec, "slottime"));
        p.linkBaud = static_cast<int>(cfg_.num(sec, "link_baud"));
        p.retry = static_cast<int>(cfg_.num(sec, "retry"));
        std::vector<std::string> d = split(cfg_.get(sec, "digis"), ',');
        for (std::size_t k = 0; k < d.size(); ++k) p.digis.push_back(ax25::Addr::make(d[k]));
        stack_->addTransport(std::unique_ptr<Transport>(new KissTransport(loop_, ts[i], p)));
    }
    if (stack_->transports().empty()) warn("no transport is enabled: nothing reaches the air");

    // ---- peer links
    const int linkSsid = static_cast<int>(cfg_.num("link", "ssid"));
    if (linkSsid >= 0) {
        peers_.reset(new PeerLinks(*stack_, linkSsid, cfg_.yes("link", "accept_unknown")));
        std::vector<std::string> ps = cfg_.named("peer");
        for (std::size_t i = 0; i < ps.size(); ++i) {
            const std::string sec = "peer." + ps[i];
            if (!cfg_.yes(sec, "enabled")) continue;
            PeerDef d;
            d.name = ps[i];
            d.call = upper(cfg_.get(sec, "call"));
            d.via = cfg_.get(sec, "via");
            d.dial = cfg_.yes(sec, "dial");
            d.retry = static_cast<int>(cfg_.num(sec, "retry"));
            d.irc = cfg_.yes(sec, "irc");
            std::string e;
            if (!peers_->add(d, e)) warn(e);
        }
        std::string e;
        if (!peers_->start(e)) warn("peer links: " + e);
    }

    // ---- IRC
    if (cfg_.yes("irc", "enabled")) {
        irc::Config ic;
        ic.serverName = cfg_.get("irc", "server_name");
        if (ic.serverName.empty()) ic.serverName = lower(std::string(stack_->mycall().call)) + ".ax25net";
        ic.network = cfg_.get("irc", "network");
        ic.description = cfg_.get("irc", "description");
        ic.motd = cfg_.get("irc", "motd");
        ic.password = cfg_.get("irc", "password");
        ic.channels = split(cfg_.get("irc", "channels"), ',');
        ic.defaultChannel = cfg_.get("irc", "default_channel");
        ic.axMode = cfg_.get("irc", "ax25_mode");
        ic.maxUsers = static_cast<int>(cfg_.num("irc", "max_users"));
        ic.maxChannels = static_cast<int>(cfg_.num("irc", "max_channels"));
        ic.nickLen = static_cast<int>(cfg_.num("irc", "nick_length"));
        ic.topicLen = static_cast<int>(cfg_.num("irc", "topic_length"));
        ic.pingSeconds = static_cast<int>(cfg_.num("irc", "ping_seconds"));
        irc_.reset(new irc::Server(loop_, ic));
        std::string host, e;
        int port = 0;
        const std::string listen = cfg_.get("irc", "listen");
        if (!listen.empty()) {
            if (!hostPort(listen, host, port)) warn("irc listen \"" + listen + "\": host:port");
            else if (!irc_->listen(host, port, e)) warn("irc: " + e);
        }
        irc::Server* srv = irc_.get();
        Stack::Acceptor userAcceptor = [srv](StreamPtr s) { srv->acceptStream(s); };
        const int ssid = static_cast<int>(cfg_.num("irc", "ssid"));
        if (ssid >= 0 && !stack_->bind(ssid, "irc", userAcceptor, e)) warn("irc: " + e);
        stack_->name("irc", "IRC chat (" + ic.serverName + ")", userAcceptor);
        if (cfg_.yes("irc", "link") && peers_) {
            stack_->name("irc-link", "IRC server link", [srv](StreamPtr s) { srv->acceptLink(s, s->remote); });
            PeerLinks* pl = peers_.get();
            pl->onUp = [srv](Link& l) {
                // the side that dialled opens the IRC link (once per link)
                if (!l.def().irc || !l.initiator()) return;
                std::string err;
                StreamPtr s = l.open("irc-link", err);
                if (s) srv->acceptLink(s, l.def().name);
                else log::warn("irc", "link to " + l.def().name + ": " + err);
            };
        }
    }

    // ---- gateway services and forwards
    gateway_.reset(new Gateway(*stack_, peers_.get()));
    std::vector<std::string> ss = cfg_.named("service");
    for (std::size_t i = 0; i < ss.size(); ++i) {
        const std::string sec = "service." + ss[i];
        if (!cfg_.yes(sec, "enabled")) continue;
        ServiceDef d;
        d.name = lower(ss[i]);
        d.ssid = static_cast<int>(cfg_.num(sec, "ssid"));
        if (!hostPort(cfg_.get(sec, "target"), d.host, d.port)) {
            warn("service " + ss[i] + ": target \"" + cfg_.get(sec, "target") + "\" is not host:port");
            continue;
        }
        d.banner = cfg_.get(sec, "banner");
        d.description = cfg_.get(sec, "description");
        d.byName = cfg_.yes(sec, "by_name");
        std::string e;
        if (!gateway_->addService(d, e)) warn(e);
    }
    std::vector<std::string> fs = cfg_.named("forward");
    for (std::size_t i = 0; i < fs.size(); ++i) {
        const std::string sec = "forward." + fs[i];
        if (!cfg_.yes(sec, "enabled")) continue;
        ForwardDef d;
        d.name = fs[i];
        if (!hostPort(cfg_.get(sec, "listen"), d.host, d.port)) {
            warn("forward " + fs[i] + ": listen \"" + cfg_.get(sec, "listen") + "\" is not host:port");
            continue;
        }
        d.remote = upper(cfg_.get(sec, "remote"));
        d.via = cfg_.get(sec, "via");
        d.peer = cfg_.get(sec, "peer");
        d.service = cfg_.get(sec, "service");
        std::string e;
        if (!gateway_->addForward(d, e)) warn(e);
    }

    // ---- node prompt on the plain callsign
    if (cfg_.yes("node", "enabled")) {
        node_.reset(new Node(*stack_, cfg_.get("node", "greeting"), cfg_.get("node", "info").empty() ? cfg_.get("station", "description") : cfg_.get("node", "info")));
        Node* n = node_.get();
        stack_->setDefaultAcceptor([n](StreamPtr s) { n->accept(s); });
    }

    // ---- host API
    if (cfg_.yes("host", "enabled")) {
        host_.reset(new HostService(*stack_, peers_.get(), static_cast<int>(cfg_.num("host", "max_clients"))));
        std::string host, e;
        int port = 0;
        if (!hostPort(cfg_.get("host", "listen"), host, port)) warn("host listen \"" + cfg_.get("host", "listen") + "\": host:port");
        else if (!host_->listen(host, port, e)) warn("host API: " + e);
    }

    // ---- IP over AX.25
    if (cfg_.yes("ip", "enabled")) {
        std::vector<IpRoute> routes;
        std::string e;
        if (!parseRoutes(cfg_.get("ip", "routes"), routes, e)) {
            warn(e);
        } else {
            std::unique_ptr<TunDevice> tun = TunDevice::open(cfg_.get("ip", "device"), e);
            if (!tun) {
                warn("ip: " + e);
            } else {
                const std::string ifname = tun->name();
                ip_.reset(new IpRouter(*stack_, std::unique_ptr<PacketDevice>(tun.release()), routes, cfg_.get("ip", "via"), static_cast<int>(cfg_.num("ip", "mtu"))));
                ip_->start();
                if (cfg_.yes("ip", "configure") &&
                    !IpRouter::configure(ifname, cfg_.get("ip", "address"), cfg_.get("ip", "netmask"), static_cast<int>(cfg_.num("ip", "mtu")), e))
                    warn(e);
            }
        }
    }
    log::info("station", call + " started: " + std::to_string(stack_->transports().size()) + " transports, " + std::to_string(stack_->services().size()) + " services");
    return true;
}

void Station::stop() {
    if (!started_) return;
    started_ = false;
    ip_.reset();
    host_.reset();
    node_.reset();
    gateway_.reset();
    irc_.reset();
    peers_.reset();
    if (stack_) stack_->stopAll();
    stack_.reset();
}

}  // namespace app
}  // namespace axn
