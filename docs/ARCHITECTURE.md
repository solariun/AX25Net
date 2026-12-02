# AX25Net — architecture

How the code is put together, for those who change it. What it does for users is in the
[README](../README.md); the wire formats are in [PROTOCOLS.md](PROTOCOLS.md); decisions
and their reasons in [spec.md](../spec.md).

## Layers

```
 src/app       ax25net: Config (schema + INI) · Station (builds it all) · Tui · main
 ─────────────────────────────────────────────────────────────────────────────────
 src/irc       IRC server: local TCP users, users over the air, server links
 src/ip        IP over AX.25: TUN / utun device, routes, UI frames PID 0xCC
 src/services  HostService (API) · Gateway (services, forwards) · Node · PeerLinks · Pipe
 ─────────────────────────────────────────────────────────────────────────────────
 src/stack     Stack (callsign, SSIDs → services, sessions) · Stream
               KissTransport (kiss-tcp, kiss-serial, kiss-mem) · VaraTransport · KissHub
 ─────────────────────────────────────────────────────────────────────────────────
 src/core      Loop (poll, timers, post) · Socket / Listener (TCP) · Log · Text
 external      AX25Toolkit (AX.25 connected mode, KISS: ax25::Kiss, Router, Connection)
               Graphicx (the TUI's widgets)
```

Each layer uses only those below it. `build/lib/libax25net.a` is core, stack, services,
irc, ip and AX25Toolkit's `ax25lib`; `build/lib/libax25net-app.a` is `src/app` without
`main`; tests link both.

## One loop, one thread

The whole stack runs on one `axn::Loop` (poll(2) over every socket, serial port and TUN
device, plus millisecond timers). Nothing in it blocks and nothing in it starts threads.
AX25Toolkit's `Router::poll()` runs from the loop (on input, and every 20 ms for its
timers).

The TUI is the only second thread: the network runs `loop.run()` on its own thread, the
interface runs Graphicx's `App::run` on the main thread and locks `loop.mutex()` (held
by the loop only while callbacks run) whenever it reads or changes the station. Lines for
the log and the IRC view cross through an inbox with its own mutex.

## Streams

Every session, whatever carries it, is a `Stream` (`src/stack/Stream.h`): `send`,
`backlog`, `close`, `state`, and the callbacks `onConnect`, `onData`, `onClose`. Three
kinds:

| Kind | Class | Carried by |
|---|---|---|
| `ax25` | `Ax25Stream` (KissTransport.cpp) | an `ax25::Connection` of the transport's `ax25::Router` |
| `vara` | `VaraStream` (VaraTransport.cpp) | VARA's data port (one at a time) |
| `link` | `ChannelStream` (PeerLink.cpp) | a channel of a peer link (itself an `ax25` or `vara` stream) |

Services take any of them, so a gateway service, the IRC server or the node prompt works
the same whether a station called directly, through VARA, or through a peer link.

Ownership: streams are `shared_ptr`; the Stack keeps every one in its session list (closed
ones for a minute, for the TUI); a service keeps the ones it serves. Callbacks are set by
whoever serves a stream and may be replaced (the node prompt hands a stream over to a
service). Callbacks are cleared when a stream closes, so lambdas that hold their own
stream leave no cycles.

AX25Toolkit calls back from inside its frame handling, so an `ax25::Connection` is never
deleted there: it is retired and deleted on the transport's next tick (a closing one after
its DISC is answered). Callbacks reach an `Ax25Stream` through a holder the stream clears
when it goes.

## Addresses and services

The Stack has one callsign. A service binds an SSID of it (`Stack::bind`); every
transport is told the whole set (`Transport::setLocals`: aliases on AX25Toolkit's Router,
`MYCALL` for VARA), and an incoming session goes to the service bound to the address the
other station called. Services may also have names (`Stack::name`), which the node prompt
and peer links open. Fixed addresses: the plain callsign is the node prompt, `[link] ssid`
(1) peer links, `[irc] ssid` (6) IRC; `[service.NAME] ssid` the gateway's.

## Back-pressure

TCP into the air: `Pipe` stops reading a TCP socket while the stream's backlog (queued and
unacknowledged bytes: `Connection::queued_bytes()`, VARA's `BUFFER`, the peer link's
carrier) is above 2 kB, and reads again below. The other way, what a station sends is
written to TCP as it comes (TCP buffers it).

## Settings

`src/app/Config.cpp` holds the one schema: every section, key, kind, default, range and
help. The INI reader and writer, `ax25net keys` / `keys-md`, the README's reference and
the TUI's settings form are all made from it, so a key added there is everywhere.
`Station` turns a `Config` into running objects; applying new settings stops the old
`Station` and starts a new one.

## Tests

No test framework: `tests/Harness.h` (`check`, a TCP client and echo server on the loop,
stations from INI text). The radio is simulated three ways: `kiss-mem` (an in-process
channel, with optional loss), the KISS hub (KISS over TCP, as separate programs would be),
and SpeedX's link engines on a simulated channel (`make test-speedx`). The TUI is tested
offscreen with Graphicx's `TestScreen`.

## Files

| Path | What |
|---|---|
| `src/core/Loop.*` | the event loop |
| `src/core/Net.*` | TCP: listen, connect, `Socket` (buffered, pausable), `Listener` |
| `src/core/Log.*`, `src/core/Text.h` | the log; string helpers and `LineSplitter` |
| `src/stack/Stream.h`, `Transport.h` | the two interfaces |
| `src/stack/KissTransport.*` | AX.25 over KISS (TCP, serial, memory) with AX25Toolkit |
| `src/stack/VaraTransport.*` | VARA's host interface |
| `src/stack/Stack.*` | callsign, services, sessions, UI frames, monitor |
| `src/stack/KissHub.*` | the pretend radio channel (`ax25net hub`) |
| `src/services/HostService.*` | the host API (PROTOCOLS.md §1) |
| `src/services/Gateway.*` | `[service.NAME]` and `[forward.NAME]` |
| `src/services/Node.*` | the node prompt (§2) |
| `src/services/PeerLink.*` | peer links and their channels (§3) |
| `src/services/Pipe.*` | TCP ⇄ Stream with back-pressure |
| `src/irc/Message.h`, `Server.*` | IRC (§4, §5) |
| `src/ip/IpRouter.*` | IP over AX.25 (§7) |
| `src/app/Config.*` | the settings schema and the INI file |
| `src/app/Station.*` | everything a Config describes, running |
| `src/app/Tui.*` | the terminal interface |
| `src/app/main.cpp` | `ax25net` |
| `tests/` | the tests (README, "Tests") |
| `etc/ax25net.example.ini` | every key, with a service, a forward, a peer and more transports |
