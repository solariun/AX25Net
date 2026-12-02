// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   tests/test_process.cpp
//  Layer:  Tests (whole programs)
//
//  What this file does
//  -------------------
//  The real program, as it is run: three processes — `ax25net hub` (a
//  pretend radio channel on KISS TCP) and two `ax25net run` daemons
//  (W1AW, N0CALL) with their own INI files, on the hub as on a KISS TNC:
//    - W1AW's host API calls N0CALL-7, a gateway to a TCP echo server in
//      this test: data both ways across the processes;
//    - their IRC servers link over a peer link: alice on W1AW and bob on
//      N0CALL see each other in #ax25 and talk;
//    - N0CALL stopped with SIGTERM exits cleanly, and alice sees bob quit.
// ============================================================================
#include <signal.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <fstream>

#include "Harness.h"

using namespace axn;

namespace {

std::vector<pid_t> g_kids;

pid_t spawn(const std::vector<std::string>& args) {
    pid_t p = ::fork();
    if (p == 0) {
        std::vector<char*> argv;
        for (std::size_t i = 0; i < args.size(); ++i) argv.push_back(const_cast<char*>(args[i].c_str()));
        argv.push_back(0);
        if (!std::getenv("AXN_TEST_LOG")) {
            FILE* n = std::freopen("/dev/null", "w", stderr);
            n = std::freopen("/dev/null", "w", stdout);
            (void)n;
        }
        ::execv(argv[0], &argv[0]);
        ::_exit(127);
    }
    g_kids.push_back(p);
    return p;
}

bool portOpen(Loop& loop, int port, int ms) {
    return loop.runUntil([&]() {
        std::string e;
        bool inProgress = false;
        int fd = tcpConnect("127.0.0.1", port, &inProgress, e);
        if (fd < 0) return false;
        bool ok = false;
        for (int i = 0; i < 50 && !ok; ++i) {
            fd_set w;
            FD_ZERO(&w);
            FD_SET(fd, &w);
            struct timeval tv = {0, 2000};
            if (::select(fd + 1, 0, &w, 0, &tv) > 0) {
                int err = 0;
                socklen_t len = sizeof err;
                ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
                ok = err == 0;
                break;
            }
        }
        ::close(fd);
        return ok;
    }, ms);
}

std::string ini(const std::string& call, int hub, int host, int irc, const std::string& more) {
    return "[station]\ncallsign = " + call + "\nlog_level = debug\n[host]\nlisten = 127.0.0.1:" + std::to_string(host) + "\n[irc]\nlisten = 127.0.0.1:" + std::to_string(irc) +
           "\n[transport.radio]\ntype = kiss-tcp\nport = " + std::to_string(hub) + "\ntxdelay = 0\nt1 = 500\nt2 = 20\nlink_baud = 1000000\nretry = 1\n" + more;
}

}  // namespace

int main(int, char** argv) {
    t::quiet();
    std::string self = argv[0];
    const std::string bin = self.substr(0, self.rfind('/') + 1) + "ax25net";
    Loop loop;
    t::Echo echo(loop, "ECHO>");
    const int hub = t::freePort(), hostA = t::freePort(), hostB = t::freePort(), ircA = t::freePort(), ircB = t::freePort();
    const std::string tag = std::to_string(::getpid());
    const std::string fa = "/tmp/axn_proc_a_" + tag + ".ini", fb = "/tmp/axn_proc_b_" + tag + ".ini";
    std::ofstream(fa.c_str()) << ini("W1AW", hub, hostA, ircA, "[peer.b]\ncall = N0CALL-1\nretry = 1\n");
    std::ofstream(fb.c_str()) << ini("N0CALL", hub, hostB, ircB,
                                     "[peer.a]\ncall = W1AW-1\ndial = no\n[service.echo]\nssid = 7\ntarget = 127.0.0.1:" + std::to_string(echo.port()) + "\n");

    spawn({bin, "hub", "--listen", "127.0.0.1:" + std::to_string(hub)});
    t::check(portOpen(loop, hub, 5000), "ax25net hub is listening");
    spawn({bin, "run", "--config", fa});
    const pid_t pb = spawn({bin, "run", "--config", fb});
    t::check(portOpen(loop, hostA, 5000) && portOpen(loop, hostB, 5000), "two ax25net run daemons are up (their host APIs answer)");

    {
        t::Client c(loop, hostA);
        c.waitFor("ready");
        loop.runFor(300);  // (the transports reach the hub)
        c.line("CONNECT N0CALL-7");
        t::check(c.waitFor("OK CONNECTED N0CALL-7 radio", 8000), "W1AW calls N0CALL-7 across processes");
        t::check(c.waitFor("ECHO>", 5000), "N0CALL's gateway reaches the echo server");
        c.consume("ECHO>");
        const std::string data(2000, 'p');
        c.send(data);
        t::check(c.waitFor(data, 15000), "2 kB both ways");
        c.close();
    }

    t::Client alice(loop, ircA), bob(loop, ircB);
    alice.line("NICK alice");
    alice.line("USER alice 0 * :Alice");
    alice.line("JOIN #ax25");
    bob.line("NICK bob");
    bob.line("USER bob 0 * :Bob");
    bob.line("JOIN #ax25");
    t::check(alice.waitFor(" 366 ") && bob.waitFor(" 366 "), "alice on W1AW's IRC, bob on N0CALL's, both in #ax25");
    t::check(alice.waitFor(":bob!bob@127.0.0.1 JOIN #ax25", 15000), "the servers link: alice sees bob");
    alice.line("PRIVMSG #ax25 :hello across processes");
    t::check(bob.waitFor(":alice!alice@127.0.0.1 PRIVMSG #ax25 :hello across processes", 8000), "a message crosses");

    ::kill(pb, SIGTERM);
    int status = 0;
    bool exited = loop.runUntil([&]() { return ::waitpid(pb, &status, WNOHANG) == pb; }, 5000);
    t::check(exited && WIFEXITED(status) && WEXITSTATUS(status) == 0, "N0CALL stops cleanly on SIGTERM");
    t::check(alice.waitFor(":bob!bob@127.0.0.1 QUIT", 15000), "alice sees bob quit with the link");

    for (std::size_t i = 0; i < g_kids.size(); ++i) ::kill(g_kids[i], SIGTERM);
    for (std::size_t i = 0; i < g_kids.size(); ++i) ::waitpid(g_kids[i], &status, 0);
    std::remove(fa.c_str());
    std::remove(fb.c_str());
    return t::summary("test_process");
}
