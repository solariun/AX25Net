// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   tests/test_irc.cpp
//  Layer:  Tests (IRC)
//
//  What this file does
//  -------------------
//  The IRC server with scripted clients:
//    - local TCP clients: registration (001, MOTD), nick in use, JOIN and
//      NAMES (the first in is operator), channel and private messages,
//      no such nick, TOPIC (+t: operators only), MODE (+o, query), LIST,
//      WHO, WHOIS, NICK changes, KICK, AWAY, ISON, USERHOST, PING, CAP,
//      commands before registering, PART, QUIT, a server password;
//    - over the air: a station types at the IRC SSID with a packet
//      terminal (chat mode: its callsign is its nick, it joins #ax25, its
//      lines are said there, /msg /nick /help work, what others say comes
//      back as text), and another station speaks IRC itself over AX.25;
//    - two linked stations: users and channels relayed both ways (JOIN,
//      PRIVMSG to a channel and to a user, TOPIC, NICK, WHOIS shows the
//      other server), a nick taken on both sides becomes "carol|1", and the
//      link going down quits the other side's users.
// ============================================================================
#include "Harness.h"

using namespace axn;

namespace {

void reg(t::Client& c, const std::string& nick) {
    c.line("NICK " + nick);
    c.line("USER " + nick + " 0 * :" + nick + " real");
}

}  // namespace

int main() {
    t::quiet();
    Loop loop;

    // ================================================================ local
    {
        std::unique_ptr<app::Station> a = t::station(loop, t::base("W1AW", "irc1") + "[irc]\nmotd = Hello\\nsecond line\n");
        if (!a) return t::summary("test_irc");
        const int port = a->irc()->port();
        t::Client c1(loop, port), c2(loop, port), c3(loop, port);
        c3.line("JOIN #ax25");
        t::check(c3.waitFor(" 451 "), "a command before registering: 451");
        c3.line("CAP LS 302");
        t::check(c3.waitFor("CAP * LS :"), "CAP LS answered (no capabilities)");
        reg(c1, "alice");
        t::check(c1.waitFor(" 001 alice ") && c1.waitFor(" 372 alice :- second line") && c1.waitFor(" 376 "), "registered: 001 and the MOTD", c1.got.substr(0, 80));
        c2.line("NICK alice");
        t::check(c2.waitFor(" 433 * alice "), "nick in use: 433");
        reg(c2, "bob");
        t::check(c2.waitFor(" 001 bob "), "bob registered");
        c1.line("JOIN #ax25");
        t::check(c1.waitFor(":alice!alice@127.0.0.1 JOIN #ax25") && c1.waitFor(" 353 alice = #ax25 :@alice") && c1.waitFor(" 366 alice #ax25 "),
                 "JOIN: echoed, NAMES with alice as operator");
        c2.line("JOIN #ax25");
        t::check(c1.waitFor(":bob!bob@127.0.0.1 JOIN #ax25"), "the channel sees bob join");
        c1.got.clear();
        c2.got.clear();
        c1.line("PRIVMSG #ax25 :hello all");
        t::check(c2.waitFor(":alice!alice@127.0.0.1 PRIVMSG #ax25 :hello all"), "a channel message reaches the others");
        loop.runFor(50);
        t::check(c1.got.find("hello all") == std::string::npos, "not echoed to its sender");
        c2.line("PRIVMSG alice :hi alice");
        t::check(c1.waitFor(":bob!bob@127.0.0.1 PRIVMSG alice :hi alice"), "a private message");
        c2.line("PRIVMSG nobody :x");
        t::check(c2.waitFor(" 401 bob nobody "), "no such nick: 401");
        c2.line("TOPIC #ax25 :bob's topic");
        t::check(c2.waitFor(" 482 bob #ax25 "), "TOPIC by a non-operator on a +t channel: 482");
        c1.line("TOPIC #ax25 :Packet radio chat");
        t::check(c2.waitFor(":alice!alice@127.0.0.1 TOPIC #ax25 :Packet radio chat"), "TOPIC set");
        c1.line("MODE #ax25 +o bob");
        t::check(c2.waitFor("MODE #ax25 +o bob"), "MODE +o");
        c1.line("MODE #ax25");
        t::check(c1.waitFor(" 324 alice #ax25 :+nt"), "MODE query: +nt");
        c2.line("NAMES #ax25");
        t::check(c2.waitFor(" 353 bob = #ax25 :@alice @bob"), "NAMES after +o");
        c2.line("LIST");
        t::check(c2.waitFor(" 322 bob #ax25 2 :Packet radio chat") && c2.waitFor(" 323 "), "LIST");
        c2.line("WHO #ax25");
        t::check(c2.waitFor(" 352 bob #ax25 alice 127.0.0.1 w1aw.ax25net alice H@ :0 alice real") && c2.waitFor(" 315 "), "WHO");
        c2.line("WHOIS alice");
        t::check(c2.waitFor(" 311 bob alice alice 127.0.0.1 * :alice real") && c2.waitFor(" 319 bob alice :@#ax25") && c2.waitFor(" 318 "), "WHOIS");
        c2.line("NICK robert");
        t::check(c1.waitFor(":bob!bob@127.0.0.1 NICK :robert"), "a nick change is seen");
        c1.line("AWAY :gone fishing");
        t::check(c1.waitFor(" 306 alice "), "AWAY");
        c2.line("PRIVMSG alice :are you there");
        t::check(c2.waitFor(" 301 robert alice :gone fishing"), "a message to someone away: 301");
        c2.line("ISON alice nobody robert");
        t::check(c2.waitFor(" 303 robert :alice robert"), "ISON");
        c2.line("USERHOST alice");
        t::check(c2.waitFor(" 302 robert :alice=-alice@127.0.0.1"), "USERHOST");
        c2.line("PING :token1");
        t::check(c2.waitFor("PONG w1aw.ax25net :token1"), "PING / PONG");
        c1.line("KICK #ax25 robert :enough");
        t::check(c2.waitFor(":alice!alice@127.0.0.1 KICK #ax25 robert :enough"), "KICK");
        c2.line("JOIN #ax25,#hf");
        t::check(c2.waitFor("JOIN #hf") && c2.waitFor(" 353 robert = #hf :@robert"), "JOIN two channels; a new one makes robert its operator");
        c2.line("PART #hf :bye hf");
        t::check(c2.waitFor("PART #hf :bye hf"), "PART");
        t::check(a->irc()->channels().size() == 1, "an empty channel goes away (the configured #ax25 stays)", std::to_string(a->irc()->channels().size()));
        c2.line("QUIT :73");
        t::check(c1.waitFor(":robert!bob@127.0.0.1 QUIT :Quit: 73") && c2.waitClosed(), "QUIT");
        c1.close();
        c3.close();
    }
    {
        std::unique_ptr<app::Station> p = t::station(loop, t::base("K9PW", "irc0") + "[irc]\npassword = s3cret\n");
        t::Client bad(loop, p->irc()->port()), good(loop, p->irc()->port());
        bad.line("PASS wrong");
        reg(bad, "eve");
        t::check(bad.waitFor(" 464 ") && bad.waitClosed(), "a wrong server password: 464, closed");
        good.line("PASS s3cret");
        reg(good, "dan");
        t::check(good.waitFor(" 001 dan "), "the right one registers");
        good.close();
        loop.runFor(50);
    }

    // ================================================================ over the air
    {
        std::unique_ptr<app::Station> a = t::station(loop, t::base("W1AW", "irc2"));
        std::unique_ptr<app::Station> b = t::station(loop, t::base("N0CALL", "irc2"));
        std::unique_ptr<app::Station> c = t::station(loop, t::base("K1ABC", "irc2"));
        t::Client alice(loop, a->irc()->port());
        reg(alice, "alice");
        alice.line("JOIN #ax25");
        alice.waitFor(" 366 ");
        // a packet terminal through N0CALL's host API (it could be any TNC)
        t::Client term(loop, b->host()->port());
        term.waitFor("ready");
        term.line("CONNECT W1AW-6");
        t::check(term.waitFor("OK CONNECTED W1AW-6"), "a station connects to the IRC SSID");
        term.send("\r");
        t::check(term.waitFor("*** Welcome to AX25Net chat on w1aw.ax25net, N0CALL.") && term.waitFor("*** you joined #ax25"),
                 "chat mode: the callsign is the nick, #ax25 joined");
        t::check(alice.waitFor(":N0CALL!n0call@N0CALL.ax25 JOIN #ax25"), "IRC clients see the station join");
        term.send("hello from the air\r");
        t::check(alice.waitFor(":N0CALL!n0call@N0CALL.ax25 PRIVMSG #ax25 :hello from the air"), "its lines are said in #ax25");
        alice.line("PRIVMSG #ax25 :hi radio");
        t::check(term.waitFor("[#ax25] <alice> hi radio\r"), "what others say comes back as text");
        alice.line("PRIVMSG N0CALL :just you");
        t::check(term.waitFor("*alice* just you\r"), "a private message, as text");
        term.send("/msg alice back to you\r");
        t::check(alice.waitFor(":N0CALL!n0call@N0CALL.ax25 PRIVMSG alice :back to you"), "/msg");
        term.send("/me waves\r");
        t::check(alice.waitFor("PRIVMSG #ax25 :\x01" "ACTION waves\x01"), "/me");
        term.send("/help\r");
        t::check(term.waitFor("/join #name"), "/help");
        term.send("/nick N0CALL-OP\r");
        t::check(alice.waitFor(":N0CALL!n0call@N0CALL.ax25 NICK :N0CALL-OP") && term.waitFor("*** you are now known as N0CALL-OP"), "/nick");
        term.send("/names\r");
        t::check(term.waitFor("*** on #ax25: @alice N0CALL-OP"), "/names");
        // another station speaks IRC itself over AX.25
        t::Client raw(loop, c->host()->port());
        raw.waitFor("ready");
        raw.line("CONNECT W1AW-6");
        raw.waitFor("OK CONNECTED");
        reg(raw, "carol");
        t::check(raw.waitFor(" 001 carol ") , "an IRC client over AX.25 (irc mode by its first line)");
        raw.line("JOIN #ax25");
        t::check(term.waitFor("*** carol joined #ax25") && alice.waitFor("carol!carol@K1ABC.ax25 JOIN #ax25"), "everyone sees carol join");
        raw.line("PRIVMSG #ax25 :raw irc here");
        t::check(term.waitFor("[#ax25] <carol> raw irc here") && alice.waitFor("PRIVMSG #ax25 :raw irc here"), "three kinds of user in one channel");
        t::check(a->irc()->userCount() == 3, "three users", std::to_string(a->irc()->userCount()));
        term.send("/quit 73 all\r");
        t::check(alice.waitFor(":N0CALL-OP!n0call@N0CALL.ax25 QUIT :Quit: 73 all"), "/quit");
        t::check(term.waitClosed(8000), "and the session ends");
        raw.close();
        alice.close();
        loop.runFor(200);
    }

    // ================================================================ two linked stations
    {
        std::unique_ptr<app::Station> a = t::station(loop, t::base("W1AW", "irc3") + "[peer.b]\ncall = N0CALL-1\nretry = 1\n");
        std::unique_ptr<app::Station> b = t::station(loop, t::base("N0CALL", "irc3") + "[peer.a]\ncall = W1AW-1\ndial = no\n");
        t::Client ca(loop, a->irc()->port()), cb(loop, b->irc()->port()), carolA(loop, a->irc()->port()), carolB(loop, b->irc()->port());
        reg(carolA, "carol");
        reg(carolB, "carol");  // (the same nick on both, before the link)
        t::check(carolA.waitFor(" 001 carol ") && carolB.waitFor(" 001 carol "), "carol on both servers before they link");
        reg(ca, "alice");
        ca.line("JOIN #ax25");
        reg(cb, "bob");
        cb.line("JOIN #ax25");
        t::check(ca.waitFor(" 366 ") && cb.waitFor(" 366 "), "alice in #ax25 on W1AW, bob in #ax25 on N0CALL");
        t::check(loop.runUntil([&]() { return a->irc()->links().size() == 1 && b->irc()->links().size() == 1 && a->irc()->links()[0].state == "linked"; }, 10000),
                 "the IRC servers link over the peer link");
        t::check(ca.waitFor(":bob!bob@127.0.0.1 JOIN #ax25") && cb.waitFor(":alice!alice@127.0.0.1 JOIN #ax25"), "each sees the other's user join #ax25");
        ca.line("PRIVMSG #ax25 :hello N0CALL side");
        t::check(cb.waitFor(":alice!alice@127.0.0.1 PRIVMSG #ax25 :hello N0CALL side"), "a channel message crosses the link");
        cb.line("PRIVMSG alice :private across");
        t::check(ca.waitFor(":bob!bob@127.0.0.1 PRIVMSG alice :private across"), "a private message crosses the link");
        ca.line("TOPIC #ax25 :one channel, two stations");
        t::check(cb.waitFor("TOPIC #ax25 :one channel, two stations"), "TOPIC crosses the link");
        ca.line("WHOIS bob");
        t::check(ca.waitFor(" 312 alice bob n0call.ax25net :via peer b"), "WHOIS: bob is on n0call.ax25net");
        ca.line("WHOIS carol|1");
        t::check(ca.waitFor(" 311 alice carol|1 carol 127.0.0.1 * :carol real") && ca.waitFor(" 312 alice carol|1 n0call.ax25net"),
                 "the other carol is carol|1 here");
        carolB.line("JOIN #ax25");
        t::check(ca.waitFor(":carol|1!carol@127.0.0.1 JOIN #ax25"), "carol|1 joins as carol|1");
        ca.line("PRIVMSG carol|1 :which carol?");
        t::check(carolB.waitFor(":alice!alice@127.0.0.1 PRIVMSG carol :which carol?"), "a message to carol|1 reaches N0CALL's carol by her own name");
        cb.line("NICK bobby");
        t::check(ca.waitFor(":bob!bob@127.0.0.1 NICK :bobby"), "a nick change crosses the link");
        ca.line("NAMES #ax25");
        t::check(ca.waitFor("alice") && ca.waitFor(" 366 alice #ax25"), "NAMES");
        t::check(ca.got.find("bobby") != std::string::npos && ca.got.find("carol|1") != std::string::npos, "NAMES lists the remote users");
        // the link goes down: N0CALL stops
        ca.got.clear();
        cb.close();
        carolB.close();
        loop.runFor(100);
        ca.got.clear();
        b.reset();
        t::check(loop.runUntil([&]() { return a->irc()->userCount() == 2; }, 15000), "N0CALL gone: its users quit on W1AW", std::to_string(a->irc()->userCount()));
        ca.close();
        carolA.close();
    }
    loop.runFor(100);
    return t::summary("test_irc");
}
