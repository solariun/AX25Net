# AX25Net — specification (spec-driven development)

What this repository is, what was decided, what is proven and what is open. Updated
with every change.

### Changelog

| Date | Change |
|---|---|
| 2026-12-02 | **The stack** (R1-R4, R6, R7, R9; E1-E6): `src/core` (loop, TCP, log), `src/stack` (Stream, Transport, KissTransport: kiss-tcp / kiss-serial / kiss-mem over AX25Toolkit, VaraTransport, Stack, KissHub), `src/services` (host API, gateway services and forwards, node prompt, peer links with channels, Pipe), `src/irc` (IRC server: local, over the air in chat or IRC mode, server links), `src/ip` (IP over AX.25 on TUN / utun). AX25Toolkit changed for it in its own repository (L1-L11 below, commits d1b7b99 and 412e1e3). Builds as `build/lib/libax25net.a`; the program and the tests come next. |
| 2026-12-02 | **Repository** (Gustavo: "add the AX25 API, use the AX25ToolKit and feel free to change it"; "TCP/IP server and client and also a peer to peer"; "a local tcp/ip service so other applications can connect"; "an IRC server so other peers can connect into it and talk to each other"; "The IRC server inside the new transport must be fully configurable via INI and via TUI"; "also have a serial ax25 connection, so we can also connect a KISS enable device"; "multi peer so we can have multiple connections over ax25"): MIT, strict C++11, submodules AX25Toolkit and Graphicx, Makefile. |

## 0. Decisions

| # | Decision |
|---|---|
| D1 | **Strict C++11, no third-party libraries**, Linux and macOS, MIT. The only code from elsewhere is the owner's own MIT submodules: AX25Toolkit and Graphicx. |
| D2 | **AX.25 is AX25Toolkit's**, not reimplemented (`ax25::Kiss`, `Router`, `Connection`). What AX25Net needed was added there, in its repository, with its tests (L1-L11), and the submodule points at that commit. |
| D3 | **One event loop, no threads in the stack** (`axn::Loop`: poll(2), millisecond timers, `post`). Everything is non-blocking; AX25Toolkit's Router is polled from the loop. The TUI is the only other thread and locks the loop's mutex (held only while callbacks run). |
| D4 | **Every session is a `Stream`**, whatever carries it: an AX.25 connection (KISS transports), VARA's one connection, or a channel of a peer link. Services see only Streams, so they work the same over all three. Streams are `shared_ptr`; AX25Toolkit connections are deleted only outside their own callbacks. |
| D5 | **Services are addresses**: an SSID of the one callsign each — the plain callsign the node prompt, `-1` peer links, `-6` IRC, the gateway's own (`-7` …). Every transport answers for all of them (Router aliases; VARA's `MYCALL` list). Services may also have names, which the node prompt (`C name`) and peer links open. |
| D6 | **The host API is AX25Net's own line protocol** (`CONNECT`, `OPEN`, `LISTEN`, `UI`, `MONITOR`, `STATUS`; then the TCP connection is the session), usable with `nc`, not AGWPE's binary protocol: smaller, documented in PROTOCOLS.md §1. AGW compatibility is left for later (P6). It binds 127.0.0.1 by default and has no password: it transmits with the station's callsign. |
| D7 | **Peer to peer = a peer link**: two stations keep ONE session (redialled when lost) and multiplex channels over it (5-byte frame header: type, channel, length) — one radio session for any number of TCP connections and the IRC link, instead of a session each. Links only from listed peers unless `accept_unknown`. |
| D8 | **IRC server-to-server is AX25Net's own relay** (PROTOCOLS.md §4: SERVER, UNICK, NICK, QUIT, JOIN, PART, KICK, PRIVMSG, NOTICE, TOPIC, CMODE, AWAY, EOB) on a peer-link channel (`irc-link`, opened by the side that dialled), not RFC 2813: a tree of stations; a nick taken on both sides becomes `nick|1` here, translated on the link; channel operators stay per server (o / v not relayed; t n m s k are). |
| D9 | **IRC over the air has two modes**: chat (a packet terminal: the AX.25 callsign is the nick and the identity, lines are said in the current channel, `/commands`, replies rendered as text) and irc (an IRC client over the session); `auto` decides on the first line. No PINGs over the air (AX.25's T3 checks the link). Nicks may start with a digit (callsigns: 2E0ABC). ASCII case mapping. |
| D10 | **VARA is a byte stream** (VARA does its own ARQ), one connection at a time; the address in VARA's `CONNECTED` line picks the service. |
| D11 | **IP over AX.25 in datagram mode**: IPv4 in UI frames PID 0xCC, static routes (longest prefix), TUN on Linux, utun on macOS, root needed; no ARP, no VC mode. Optional (`[ip] enabled = no` by default). |
| D13 | **Bytes pass unchanged** through gateways, forwards and the host API (no CR / LF translation); line-oriented parts (node, chat, host commands, IRC) accept CR, LF or CR LF and answer CR to packet terminals, CR LF on TCP. |

## 1. Files and build

| Path | Contents |
|---|---|
| `src/core/` | Loop, Net (Socket, Listener), Log, Text |
| `src/stack/` | Stream, Transport, KissTransport, VaraTransport, Stack, KissHub |
| `src/services/` | HostService, Gateway, Node, PeerLink, Pipe |
| `src/irc/` | Message, Server |
| `src/ip/` | IpRouter, TunDevice |
| `external/AX25Toolkit`, `external/Graphicx` | submodules: AX.25 and KISS; the TUI's widgets |

`make build/lib/libax25net.a` (the program comes next).

### AX25Toolkit changes made for AX25Net (in its repository)

| # | Change |
|---|---|
| L1 | `Router::add_local` / `remove_local` / `is_local` / `aliases()`: local addresses besides mycall; `Connection::local()` is the address called |
| L2 | `Router::connect(remote, local, digis)` |
| L3 | connected-mode frames processed only after every digipeater repeated them; answers through the reversed path (`Connection::path()`) |
| L4 | no DM in answer to a DM |
| L5 | `Kiss` keeps what a full socket cannot take (`tx_pending()`, 1 MiB) instead of cutting frames |
| L6 | `Kiss::eof()` |
| L7 | `Kiss::poll()` reads up to 64 KiB a call |
| L8 | `Kiss::set_port()` (multi-port TNCs) |
| L9 | `Connection::queued_bytes()` (back-pressure) |
| L10 | `ini.hpp`: values may start with or contain `#` |
| L11 | `Kiss::on_tx` (monitors) |

## 2. Requirements

| # | Requirement | Status |
|---|---|---|
| R1 | The AX.25 API from AX25Toolkit, changed where needed | done: L1-L11, 192 AX25Toolkit tests pass (E1) |
| R2 | TCP/IP server, client and peer to peer | built, not yet tested |
| R3 | A local TCP service other applications connect to | built, not yet tested |
| R4 | An IRC server peers connect to and talk; RFC 1459 / 2812 core; linking across stations | built, not yet tested |
| R5 | The IRC server fully configurable via INI and TUI | to do |
| R6 | Transports: KISS over TCP (SpeedX, Direwolf, VARA KISS), KISS serial, VARA host interface | built, not yet tested |
| R7 | Many simultaneous sessions, several transports at once | built, not yet tested |
| R8 | TUI (transports, sessions, IRC, every setting, log) and a headless daemon | to do |
| R9 | IP over AX.25 (TUN / utun), optional, privileged | built, not yet tested |
| R10 | Linux and macOS | built, not yet tested |
| R11 | spec.md (SDD) and a full README with docs/, updated with every change | to do |

## 3. Evidence

| # | What | Result |
|---|---|---|
| E1 | AX25Toolkit `test/test_ax25lib.cpp` | 192 / 192 (11 new for L1-L11), run with a minimal GoogleTest stand-in (GoogleTest is not installed here); its programs build without warnings |


## 4. Open problems

| # | Problem | Next step |
|---|---|---|
| P1 | Nothing here is tested yet. | The tests, with the program (next). |

## 5. Plan

Linux build and test (P1) → on the air with SpeedX between two stations (P3) → back-pressure
toward slow links (P5) → AGW-compatible host port (P6) → IP: ARP and root runs (P2) →
NET/ROM-style routing between peer links.
