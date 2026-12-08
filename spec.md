# AX25Net — specification (spec-driven development)

What this repository is, what was decided, what is proven and what is open. Updated
with every change.

### Changelog

| Date | Change |
|---|---|
| 2026-12-08 | **Automatic submodule update in the Makefile** ("add to all make files that use submodules automatic git submodule update and recursively update, and add UPDATE=0 to avoid it"): every `make` first runs `git submodule sync --recursive` and `git submodule update --init --recursive` from the repository root (only in a git checkout: `.git` exists, a directory or a file); offline or on any failure it prints one warning to stderr and builds with the submodules as they are. `make UPDATE=0` skips it. Mentioned in the Makefile's usage comment and the README's build section. |
| 2026-12-04 | **TUI colors: `-t` / `--truecolor` (default) and `--256`** — the terminal interface draws in 24-bit color, or with `--256` in the xterm 256-color palette (older terminals, slow links), as TUIRadio does; `runTui(..., trueColor)` sets the Graphicx App's ColorMode. Checked in a pseudo-terminal: only 38;2 colors by default, only 38;5 with `--256`. |
| 2026-12-02 | **Documentation** (R11): README (build, quick start, the program, the TUI, transports, services, peer links, IRC, IP, the configuration reference for every key — made by `ax25net keys-md` from the schema — and the tests), docs/PROTOCOLS.md (host API, node prompt, peer link, IRC server link, IRC over the air, VARA as used, IP over AX.25, KISS hub), docs/ARCHITECTURE.md; `etc/ax25net.example.ini`. |
| 2026-12-02 | **The program** (R5, R8; E7-E10): `src/app` — Config (one schema: sections, keys, kinds, defaults, ranges, help; strict INI reading, complete writing), Station (everything a Config describes, on one loop), `ax25net run` (daemon, SIGINT / SIGTERM), `tui` (Graphicx: Station, Sessions, IRC, Settings, Log; `make check-no-render`), `config`, `keys`, `keys-md`, `hub`; options `--config --set --callsign --save --for --listen`. Tests `test_settings` 27, `test_tui` 21, `test_process` 10 (three real processes), and the optional `make test-speedx` 7 (two SpeedX KISS TNCs). |
| 2026-12-02 | **The stack** (R1-R4, R6, R7, R9; E1-E6): `src/core` (loop, TCP, log), `src/stack` (Stream, Transport, KissTransport: kiss-tcp / kiss-serial / kiss-mem over AX25Toolkit, VaraTransport, Stack, KissHub), `src/services` (host API, gateway services and forwards, node prompt, peer links with channels, Pipe), `src/irc` (IRC server: local, over the air in chat or IRC mode, server links), `src/ip` (IP over AX.25 on TUN / utun). AX25Toolkit changed for it in its own repository (L1-L11 below, commits d1b7b99 and 412e1e3). Tests `test_kiss` 14, `test_ax25` 24, `test_host` 35, `test_irc` 64, `test_vara` 15, `test_serial` 8, `test_ip` 12. |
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
| D12 | **One settings schema** (`src/app/Config.cpp`) makes the INI file (every key written, with its help), `ax25net keys` / `keys-md`, the README's reference and the TUI's form. Reading is strict (unknown keys, ranges, choices are errors with their line). Comments are whole lines only, so values may contain `#` and `;` (`#ax25`, a MOTD). Applying new settings restarts the station. |
| D13 | **Bytes pass unchanged** through gateways, forwards and the host API (no CR / LF translation); line-oriented parts (node, chat, host commands, IRC) accept CR, LF or CR LF and answer CR to packet terminals, CR LF on TCP. |
| D14 | **Tests without a framework** (`tests/Harness.h`), the radio simulated by an in-process KISS channel (with loss), the KISS hub (KISS TCP, separate programs) and, optionally, SpeedX's engines on a simulated channel; the TUI offscreen (Graphicx TestScreen); the program itself as three processes. |

## 1. Files and build

| Path | Contents |
|---|---|
| `src/core/` | Loop, Net (Socket, Listener), Log, Text |
| `src/stack/` | Stream, Transport, KissTransport, VaraTransport, Stack, KissHub |
| `src/services/` | HostService, Gateway, Node, PeerLink, Pipe |
| `src/irc/` | Message, Server |
| `src/ip/` | IpRouter, TunDevice |
| `src/app/` | Config, Station, Tui, main (`ax25net`) |
| `external/AX25Toolkit`, `external/Graphicx` | submodules: AX.25 and KISS; the TUI's widgets |
| `tests/` | test_kiss, test_ax25, test_host, test_irc, test_settings, test_vara, test_serial, test_ip, test_tui, test_process; `tests/speedx/test_speedx` (optional) |
| `docs/` | PROTOCOLS.md, ARCHITECTURE.md |
| `etc/ax25net.example.ini` | every key, with a service, a forward, a peer, VARA and serial transports |

`make` (library `build/lib/libax25net.a`, `bin/ax25net`), `make test`, `make test-speedx`
(SPEEDX=path, default ../SpeedX), `make install`, `make clean`.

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
| R2 | TCP/IP server, client and peer to peer | done: gateway services (server), forwards and the host API's CONNECT / OPEN (client), peer links with channels (E3) |
| R3 | A local TCP service other applications connect to | done: the host API (E3, E9) |
| R4 | An IRC server peers connect to and talk; RFC 1459 / 2812 core; linking across stations | done: local, over the air (chat and IRC modes), linked servers (E4, E9, E10) |
| R5 | The IRC server fully configurable via INI and TUI | done: 17 `[irc]` keys, all in the file and the form (E5, E7) |
| R6 | Transports: KISS over TCP (SpeedX, Direwolf, VARA KISS), KISS serial, VARA host interface | done (E2, E6, E8, E10) |
| R7 | Many simultaneous sessions, several transports at once | done (E2) |
| R8 | TUI (transports, sessions, IRC, every setting, log) and a headless daemon | done (E7, E9) |
| R9 | IP over AX.25 (TUN / utun), optional, privileged | done without the kernel device (E11); the real TUN / utun not run here (P2) |
| R10 | Linux and macOS | macOS built and tested; Linux written for (tun, `-lutil`, `MSG_NOSIGNAL`) but not built here (P1) |
| R11 | spec.md (SDD) and a full README with docs/, updated with every change | done |

## 3. Evidence

All on macOS (Apple clang, `-std=c++11 -Wall -Wextra -Wpedantic`, no warnings), `make test`
five times in a row without a failure: 230 checks in 10 tests.

| # | What | Result |
|---|---|---|
| E1 | AX25Toolkit `test/test_ax25lib.cpp` | 192 / 192 (11 new for L1-L11), run with a minimal GoogleTest stand-in (GoogleTest is not installed here); its programs build without warnings |
| E2 | `test_ax25` 24/24, `test_kiss` 14/14 | KISS framing; two stacks in memory: 6 kB echoed whole, five sessions at once (four SSIDs of one station and a third station) each with its own 1.5 kB, sessions both ways, closing from either end, a call nobody answers gives up, 2 kB whole and in order on a channel losing 20 % of its frames; over KISS TCP through the hub: 4 kB, the TNC going away (sessions closed) and coming back (both reconnect, a new session works) |
| E3 | `test_host` 35/35 | host API CONNECT to a remote gateway service and back (3 kB), typed-ahead data, ERR for no answer, the node prompt handing a session to a service, a forward port, a peer link coming up by itself with three channels at once (two services and the IRC link), an unknown service refused, LISTEN, UI frames, the monitor, STATUS |
| E4 | `test_irc` 64/64 | registration, MOTD, 433, JOIN / NAMES (first in is operator), channel and private messages, 401, TOPIC under +t, MODE +o and query, LIST, WHO, WHOIS, NICK, AWAY / 301, ISON, USERHOST, PING, CAP, 451, KICK, PART, QUIT, a server password; a packet terminal over AX.25 in chat mode (callsign nick, #ax25, text both ways, /msg /me /nick /names /help /quit) next to an IRC client over AX.25 and a TCP one; two linked servers: JOIN, channel and private messages, TOPIC, WHOIS across, `carol|1`, NICK across, link loss quitting the remote users |
| E5 | `test_settings` 27/27 | round trip of every key (82 in the schema), `#` `;` `=` in values, assignments, strict errors with line numbers |
| E6 | `test_serial` 8/8 | kiss-serial on a pseudo-terminal: KISS TXDELAY / P / SLOTTIME sent, the station calls an AX25Toolkit station on the master side (2.5 kB echoed), and is called on its gateway SSID |
| E7 | `test_tui` 21/21 | offscreen: every page renders its data, keys 1-5, one form field per key of every section, adding a section adds its fields, Apply and save writes the file and restarts the station |
| E8 | `test_vara` 15/15 | against a fake VARA pair: MYCALL with every local address, BW2300, init commands, LISTEN ON, CONNECT, the called service by SSID, 5 kB, one connection at a time, DISCONNECT, no answer, the modem away and back |
| E9 | `test_process` 10/10 | `ax25net hub` and two `ax25net run` daemons as processes with INI files: a session across them to a gateway service, linked IRC, a clean exit on SIGTERM and the remote user's QUIT |
| E10 | `make test-speedx` 7/7 | two stations, each on a SpeedX KISS TNC over TCP, SpeedX's link engines on a simulated channel: a gateway session with 1 kB both ways and chat-mode IRC, through SpeedX bursts |
| E11 | `test_ip` 12/12 | routes (longest prefix), IPv4 packets through UI frames PID 0xCC between two stations both ways, a third station not taking them, drops counted (no route, too big) |
| E12 | the README's two-station demo, run by hand | `ax25net hub` and two `ax25net run`, `nc` to the host API: CONNECT to the node, `c irc`, chat mode — the transcript in the README is that run's output |

## 4. Open problems

| # | Problem | Next step |
|---|---|---|
| P1 | Not built or run on Linux here (no Linux machine or GCC available). | Build and `make test` on Linux (GCC and clang); fix what GCC warns about. |
| P2 | The kernel TUN / utun device needs root and was not opened here; no ARP (PID 0xCD), no VC mode, IPv4 only. | Run as root on both systems; ARP; IP over VC sessions. |
| P3 | No real radio yet: SpeedX only on its simulated channel, VARA only against a fake, Direwolf and serial TNCs not tried. | Two stations on air with SpeedX; VARA HF on a real modem; a hardware TNC. |
| P4 | IRC: links must form a tree (no loop detection); no bans, invites or limits; operators per server; nicks over the air are the AX.25 callsign, as trusted as AX.25 itself. | Server ids and loop detection; +b / +i / +l; optional signed chat registration. |
| P5 | Output toward a slow link is not bounded: what IRC or a TCP service sends to a station waits in the session's queue however large. | Back-pressure from AX.25 to IRC (drop or hold) and to gateway TCP (pause reading the TCP side, as Pipe already does the other way). |
| P6 | The host API has no password and is not AGWPE-compatible. | An optional shared secret; an AGW-compatible port for existing programs. |
| P7 | Peer-link channels have no flow control of their own: one busy channel delays the others. | Per-channel credit; round-robin sending. |
| P8 | AX25Toolkit's suite was run with a GoogleTest stand-in, not GoogleTest. | Its CI runs GoogleTest. |
| P9 | Applying settings in the TUI restarts the whole station (open sessions end). | Apply section by section where possible. |
| P10 | AX25Toolkit's AX.25 is modulo 8 only (no SREJ, no modulo 128) and never sends RNR when the application is slow. | Modulo 128 and RNR in AX25Toolkit. |

## 5. Plan

Linux build and test (P1) → on the air with SpeedX between two stations (P3) → back-pressure
toward slow links (P5) → AGW-compatible host port (P6) → IP: ARP and root runs (P2) →
NET/ROM-style routing between peer links.
