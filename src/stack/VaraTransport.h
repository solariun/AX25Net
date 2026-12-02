// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/stack/VaraTransport.h
//  Layer:  Stack (VARA)
//
//  What this file does
//  -------------------
//  A VARA HF / FM modem through its TCP host interface: commands and
//  replies as CR-ended lines on the command port (default 8300), the
//  connection's bytes on the data port (command port + 1):
//      -> MYCALL N0CALL N0CALL-6 ...   (every local address)
//      -> BW2300                        (HF; empty bandwidth: not sent)
//      -> LISTEN ON
//      -> CONNECT N0CALL W1AW-7         (ours, theirs)
//      <- CONNECTED N0CALL W1AW-7 2300  (or, called: CONNECTED W1AW N0CALL-6 ...)
//      <- BUFFER 120                    (bytes not yet sent: the backlog)
//      -> DISCONNECT  (ABORT if it hangs)   <- DISCONNECTED
//  VARA does its own ARQ, so a connection is a byte stream (no AX.25
//  inside); one connection at a time.  No UI frames.  Reconnects to the
//  modem every `retry` seconds while it is away.
// ============================================================================
#ifndef AXN_STACK_VARATRANSPORT_H
#define AXN_STACK_VARATRANSPORT_H

#include <memory>
#include <string>
#include <vector>

#include "core/Loop.h"
#include "core/Net.h"
#include "core/Text.h"
#include "stack/Transport.h"

namespace axn {

struct VaraParams {
    std::string host;
    int port;               // command port; data = dataPort (0: port + 1)
    int dataPort;
    std::string bandwidth;  // "500", "2300", "2750" (HF) or "" (FM, or leave as is)
    bool listen;            // answer calls
    int connectTimeout;     // seconds
    int retry;              // seconds between modem reconnects
    std::vector<std::string> init;  // extra commands sent after MYCALL
    VaraParams() : host("127.0.0.1"), port(8300), dataPort(0), bandwidth("2300"), listen(true), connectTimeout(120), retry(5) {}
};

class VaraStream;

class VaraTransport : public Transport {
public:
    VaraTransport(Loop& loop, const std::string& name, const VaraParams& p);
    ~VaraTransport();

    std::string type() const { return "vara"; }
    std::string endpoint() const;
    bool up() const { return up_; }
    std::string status() const;
    void start();
    void stop();
    void setLocals(const ax25::Addr& mycall, const std::vector<ax25::Addr>& aliases);
    StreamPtr connect(const ax25::Addr& remote, const ax25::Addr& local, std::string& error);
    int sessions() const;
    // VARA's state words, for the TUI.
    bool busy() const { return busy_; }
    bool ptt() const { return ptt_; }

private:
    friend class VaraStream;
    void open();
    void down(const std::string& why);
    void command(const std::string& line);
    void onLine(const std::string& line);
    void sendMycall();
    bool isLocal(const std::string& call) const;
    void streamSend(const std::uint8_t* d, std::size_t n);
    void streamClose();

    Loop& loop_;
    VaraParams p_;
    ax25::Addr mycall_;
    std::vector<ax25::Addr> aliases_;
    std::unique_ptr<Socket> cmd_, data_;
    LineSplitter lines_;
    bool started_, up_, busy_, ptt_;
    std::string status_;
    int retryTimer_, connectTimer_, abortTimer_;
    std::shared_ptr<VaraStream> current_;
    std::size_t buffer_;
    std::shared_ptr<bool> alive_;
};

}  // namespace axn

#endif
