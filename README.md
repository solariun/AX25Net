# AX25Net

An AX.25 / TCP-IP / IRC network stack for amateur radio. Strict C++11, no third-party
libraries, Linux and macOS, MIT licence.

* **AX.25** connected mode and UI frames, through
  [AX25Toolkit](https://github.com/solariun/AX25Toolkit) — many sessions at once, on
  several transports at once.
* **Transports** — a KISS TNC over TCP ([SpeedX](https://github.com/solariun/SpeedX)'s
  `speedx run`, Direwolf, VARA's KISS port), a KISS TNC on a serial port or
  pseudo-terminal (any baud), and **VARA** HF / FM through its TCP host interface.
* **A local host API** — other programs on the machine open sessions to stations
  (`CONNECT W1AW-7`), wait for calls (`LISTEN 9`) and send UI frames, over a plain-text
  TCP protocol you can drive with `nc`.
* **Gateway** — stations that call an SSID reach a local TCP service (a BBS, a chat, a
  web server); local TCP ports reach remote stations' services (the client side).
* **Peer links** — two AX25Net stations keep one session between them and carry any number
  of channels over it (services, the IRC link): peer to peer.
* **An IRC server** — IRC clients connect locally; stations connect over the air with a
  packet terminal (their callsign is their nick) or an IRC client; linked stations share
  their channels. Every setting in the INI file and in the TUI.
* **IP over AX.25** (optional, needs root) — a TUN / utun interface, IPv4 in UI frames
  with PID 0xCC.
* **A terminal interface** (Graphicx) and a **headless daemon**.

```
 Station   Sessions   IRC   Settings   Log   Close session   UI frame...   Restart   Quit
 AX25Net  W1AW   host API :8100   IRC :6667
 1 Station   2 Sessions   3 IRC   4 Settings   5 Log
╭─ Channels ──────────────────────────────────╮ ╭─ Users ──────────────────────────────────────────────────────────╮
│ Channel         Users Modes   Topic         │ │ Nick         Mode    Server             Via            Channels Idle │
│ #ax25               2 +nt                   │ │ bob          remote  n0call.ax25net     peer n0call    #ax25       2 │
│                                             │ │ alice        irc     w1aw.ax25net       tcp 127.0.0.1… #ax25       0 │
╰─────────────────────────────────────────────╯ ╰──────────────────────────────────────────────────────────────────╯
╭─ IRC server links ───────────────────────────────────────────────────────────────────────────────────────────────────╮
│ Peer         Server                   State      Users                                                               │
│ n0call       n0call.ax25net           linked     1                                                                   │
╰──────────────────────────────────────────────────────────────────────────────────────────────────────────────────────╯
╭─ IRC: what happens ──────────────────────────────────────────────────────────────────────────────────────────────────╮
│*** linked with n0call.ax25net (peer n0call)                                                                          │
│[#ax25] *** alice joined                                                                                              │
│*** bob is on n0call.ax25net (via peer n0call)                                                                        │
│[#ax25] *** bob joined                                                                                                │
│[#ax25] <alice> good evening from W1AW                                                                                │
│[#ax25] <bob> hi alice, 73 from N0CALL                                                                                │
╰──────────────────────────────────────────────────────────────────────────────────────────────────────────────────────╯
 ON AIR  1/1 transports up  2 sessions  2 IRC users                         1-5 pages  x close  u UI  r restart  q quit
```

## Build

```bash
git clone --recursive https://github.com/solariun/AX25Net.git
```

```bash
cd AX25Net && make
```

```bash
make test
```

```bash
sudo make install
```

A C++11 compiler (clang++ or g++) and make; nothing else. The submodules are
[AX25Toolkit](https://github.com/solariun/AX25Toolkit) (`external/AX25Toolkit`: AX.25
and KISS) and [Graphicx](https://github.com/solariun/Graphicx) (`external/Graphicx`: the
TUI's widgets); after a plain clone, `git submodule update --init`. `make` builds
`build/lib/libax25net.a` and `bin/ax25net`; `make install` puts `ax25net` in
`/usr/local/bin` (`PREFIX=` to change it). Every `make` first fetches / updates the submodules (`git submodule update --init --recursive`); `make UPDATE=0` skips that.

## Quick start

On the air with SpeedX (or Direwolf, or any KISS TNC on TCP port 8001):

```bash
speedx run --callsign N0CALL
```

```bash
ax25net tui --callsign N0CALL --save
```

`--save` writes `~/.config/ax25net/ax25net.ini` with every key; edit it, or use the TUI's
Settings page (4). The TUI draws in 24-bit color; `--256` uses the xterm 256-color palette
instead (older terminals, slow links). The station is then:

| Address | What answers |
|---|---|
| `N0CALL` | the node prompt: services, `C <service>`, info, bye |
| `N0CALL-1` | peer links (other AX25Net stations) |
| `N0CALL-6` | the IRC server |
| `N0CALL-7` … | your gateway services (`[service.NAME] ssid`) |
| `127.0.0.1:8100` | the host API, for programs on this machine |
| `127.0.0.1:6667` | the IRC server, for IRC clients on this machine |

Two stations on one machine, no radio (the hub is a pretend channel):

```bash
ax25net hub --listen 127.0.0.1:8001
```

```bash
ax25net run --config a.ini --callsign W1AW --set host.listen=127.0.0.1:8100 --set irc.listen=127.0.0.1:6667 --save
```

```bash
ax25net run --config b.ini --callsign N0CALL --set host.listen=127.0.0.1:8200 --set irc.listen=127.0.0.1:6668 --save
```

```bash
nc 127.0.0.1 8100
```

```
AX25NET/1 W1AW ready (HELP for commands)
CONNECT N0CALL
OK CONNECTED N0CALL radio
AX25Net node N0CALL
Services:
  irc        N0CALL-6   IRC chat (n0call.ax25net)
Commands: S services, C <service> connect, I info, B bye
N0CALL> c irc
*** connected to irc
                                      (Enter: a person, so chat mode)
*** Welcome to the AX25Net IRC network W1AW!w1aw@W1AW.ax25
- Welcome to AX25Net IRC. 73!
*** Welcome to AX25Net chat on n0call.ax25net, W1AW. /help for commands.
*** you joined #ax25
*** on #ax25: @W1AW
hello from W1AW
```

## The program

```
ax25net [run|tui|config|keys|keys-md|hub|version|help] [options]
```

| Command | What |
|---|---|
| `run` (default) | the station, headless: a daemon. Logs to stderr (and `log_file`); SIGINT / SIGTERM stop it cleanly |
| `tui` | the station in a terminal interface |
| `config` | print the settings in force: the whole INI, every key |
| `keys` | every setting: default, range, meaning (`keys-md`: as the Markdown tables below) |
| `hub` | a KISS-over-TCP hub: a pretend radio channel for stacks on one machine |

| Option | What |
|---|---|
| `--config PATH` | the settings file (default `~/.config/ax25net/ax25net.ini`, or `$AX25NET_CONFIG`) |
| `--set SECTION.KEY=VALUE` | change a setting, repeatable: `--set irc.ssid=6`, `--set transport.radio.port=8101` (a new `[transport.NAME]` is made by setting one of its keys) |
| `--callsign CALL` | the same as `--set station.callsign=CALL` |
| `--save` | write the settings, with the changes, to the file |
| `--for SECONDS` | `run`: stop after this long |
| `--listen HOST:PORT` | `hub`: where to listen (default `127.0.0.1:8001`) |

A systemd unit for the daemon:

```ini
[Unit]
Description=AX25Net
After=network.target

[Service]
ExecStart=/usr/local/bin/ax25net run --config /etc/ax25net.ini
Restart=on-failure

[Install]
WantedBy=multi-user.target
```

### The terminal interface

| Page (key) | What |
|---|---|
| 1 Station | the transports (type, endpoint, state, sessions, frames in / out), the peer links, the services and their addresses |
| 2 Sessions | every AX.25, VARA and peer-link session: via, local, remote, direction, state, service, bytes in / out, queued, age; `x` closes the selected one |
| 3 IRC | channels (users, modes, topic), users (local, chat, remote; via; channels; idle), server links, and a live view of everything said and done |
| 4 Settings | every key of every section of the INI file as a form (text, numbers, check boxes, choices; the help as the tooltip); `Add section...` / `Remove section...` (`transport.NAME`, `service.NAME`, `forward.NAME`, `peer.NAME`); `Apply and save` checks, saves and restarts the station; `Revert` |
| 5 Log | the log |

`u` sends a UI frame to every KISS transport, `r` restarts the station, `q` quits. The
program draws nothing itself: every cell comes from Graphicx widgets (`make
check-no-render`).

## Transports

Any number at once, each a `[transport.NAME]`. Sessions go out on the transport named
(`VIA`, `via =`) or on the first that is up; calls come in on all.

| `type` | What | Keys |
|---|---|---|
| `kiss-tcp` | a KISS TNC on TCP: SpeedX (`speedx run`, port 8001), Direwolf (8001), VARA's KISS port, `ax25net hub` | `host`, `port` |
| `kiss-serial` | a KISS TNC on a serial port or pseudo-terminal: a hardware TNC, SpeedX's `/tmp/speedx-kiss`, a Bluetooth bridge ([BTKissBridge](https://github.com/solariun/BTKissBridge)) | `device`, `baud` |
| `vara` | VARA HF or FM through its TCP host interface (command 8300, data 8301); VARA does its own ARQ, one connection at a time | `host`, `port`, `data_port`, `bandwidth`, `vara_listen`, `connect_timeout`, `vara_init` |
| `kiss-mem` | an in-process channel (tests, demos) | `channel`, `loss` |

KISS transports run AX.25 here (AX25Toolkit): `mtu`, `window`, `t1`, `t2`, `t3`, `n2`,
`digis`; the KISS parameters `txdelay`, `persist`, `slottime` and `kiss_port` are sent to
the TNC when it opens. They reconnect by themselves every `retry` seconds while the TNC is
away.

## Services

**The node prompt** answers the plain callsign: the service list, `C <service>` to
connect, `I` for info, `B` for bye ([PROTOCOLS.md §2](docs/PROTOCOLS.md)).

**Gateway** — `[service.NAME]` joins stations that call its SSID (or `C NAME` at the
node, or open it over a peer link) to a local TCP service:

```ini
[service.bbs]
ssid = 7
target = 127.0.0.1:6300
description = the club BBS
```

Bytes pass unchanged both ways (a packet terminal sends CR at the end of a line).

**Forwards** (the client side) — `[forward.NAME]` listens on a local TCP port; each
connection becomes a session to a remote station's service, directly or as a channel of a
peer link:

```ini
[forward.w1aw-bbs]
listen = 127.0.0.1:2323
remote = W1AW-7

[forward.w1aw-chat]
listen = 127.0.0.1:2324
peer = w1aw
service = chat
```

`telnet 127.0.0.1 2323` is then a session to W1AW-7.

**The host API** (`[host]`, `127.0.0.1:8100`) — for programs: `CONNECT`, `OPEN`,
`LISTEN`, `UI`, `MONITOR`, `STATUS` ([PROTOCOLS.md §1](docs/PROTOCOLS.md)). It sends with
your callsign and has no password: keep it on 127.0.0.1.

## Peer links

Two AX25Net stations keep one session between them, redialled when lost, carrying any
number of channels (forwards, `OPEN`, the IRC link) — [PROTOCOLS.md §3](docs/PROTOCOLS.md).
On W1AW:

```ini
[peer.n0call]
call = N0CALL-1
```

On N0CALL (waits for W1AW's call; links come only from listed peers unless
`[link] accept_unknown = yes`):

```ini
[peer.w1aw]
call = W1AW-1
dial = no
```

## IRC

The server (`[irc]`) is reachable three ways:

* **IRC clients on the machine** — `irssi -c 127.0.0.1 -p 6667`, WeeChat, HexChat …
  (`password` for `PASS`, if set).
* **Over the air** — a station connects to the IRC SSID (`N0CALL-6`) or types `C irc` at
  the node prompt. With a packet terminal it is in **chat mode**: its callsign is its nick,
  it joins `default_channel`, its lines are said there, and `/join`, `/msg`, `/me`,
  `/nick`, `/topic`, `/names`, `/list`, `/who`, `/whois`, `/away`, `/quit`, `/help` work;
  what others say comes back as `[#ax25] <alice> hello`. An IRC client speaking the
  protocol over the session works too (`ax25_mode`: `auto` tells them apart by the first
  line) — [PROTOCOLS.md §5](docs/PROTOCOLS.md).
* **Linked servers** — over a peer link with `irc = yes`, two stations' servers relay
  users, channels, messages, topics and nick changes, so `#ax25` spans both; a nick taken
  on both sides shows as `carol|1` — [PROTOCOLS.md §4](docs/PROTOCOLS.md).

Commands: PASS NICK USER CAP PING PONG QUIT JOIN PART PRIVMSG NOTICE TOPIC NAMES LIST WHO
WHOIS WHOWAS MODE (channel `t n m s k o v`, user `i`) KICK MOTD LUSERS VERSION TIME AWAY
ISON USERHOST. A transcript at a packet terminal:

```
*** Welcome to AX25Net chat on w1aw.ax25net, N0CALL. /help for commands.
*** you joined #ax25
*** on #ax25: @alice N0CALL
[#ax25] <alice> hi radio
hello from the air
*alice* just you
/msg alice back to you
/quit 73
```

## IP over AX.25

```ini
[ip]
enabled = yes
address = 44.0.0.1
netmask = 255.255.255.0
routes = 44.0.0.2/32=N0CALL, 44.0.0.0/24=W1AW-5@radio
```

```bash
sudo ax25net run
```

Each IPv4 packet the interface gives becomes a UI frame with PID 0xCC to the route's
callsign (longest prefix wins), and back — [PROTOCOLS.md §7](docs/PROTOCOLS.md). Linux:
`/dev/net/tun` (`ax0`); macOS: `utun`. Needs root (or `CAP_NET_ADMIN`); `configure =
yes` gives the interface its address with `ip` or `ifconfig` / `route`.

## Configuration reference

Every key (`ax25net keys` prints the same; `etc/ax25net.example.ini` is a full file). INI
comments are whole lines starting with `#` or `;`, so values may contain both (`#ax25`).
Booleans: yes / no (true / false, on / off, 1 / 0). Reading is strict: an unknown section
or key, a number out of range or a word not among the choices is an error with its line.

#### `[station]` - The station

| Key | Default | Values | Meaning |
|---|---|---|---|
| `callsign` | `N0CALL` | text | your callsign (with an SSID if you want one); every service answers on an SSID of it |
| `description` | `AX25Net station` | text | a line about the station (node prompt, IRC server description) |
| `log_level` | `info` | debug, info, warn, error | the least important log lines kept |
| `log_file` | (empty) | text | also append the log to this file (empty: none) |
| `monitor` | `no` | yes / no | log every AX.25 frame heard and sent |

#### `[host]` - Local host API (other programs open sessions through it)

| Key | Default | Values | Meaning |
|---|---|---|---|
| `enabled` | `yes` | yes / no | the local host API for other programs (docs/PROTOCOLS.md 1) |
| `listen` | `127.0.0.1:8100` | text | address:port it listens on (keep it on 127.0.0.1: it can send with your callsign) |
| `max_clients` | `16` | 1 to 1000 | programs connected at once |

#### `[node]` - Node prompt on the plain callsign

| Key | Default | Values | Meaning |
|---|---|---|---|
| `enabled` | `yes` | yes / no | a prompt on the plain callsign (S services, C <service>, I info, B bye) |
| `greeting` | (empty) | text | first line a station sees (empty: "AX25Net node CALL") |
| `info` | (empty) | text | what I (info) shows |

#### `[irc]` - IRC server

| Key | Default | Values | Meaning |
|---|---|---|---|
| `enabled` | `yes` | yes / no | the IRC server |
| `server_name` | (empty) | text | its name (empty: callsign.ax25net, lower case) |
| `network` | `AX25Net` | text | network name shown to clients |
| `description` | `AX25Net IRC over amateur radio` | text | server description (WHOIS, links) |
| `listen` | `127.0.0.1:6667` | text | local TCP address:port for IRC clients (empty: none) |
| `ssid` | `6` | -1 to 15 | SSID stations connect to over the air (-1: none; also "C irc" at the node) |
| `ax25_mode` | `auto` | auto, irc, chat | over the air: chat (a packet terminal: callsign = nick, /commands), irc (an IRC client), auto (decided by the first line) |
| `motd` | `Welcome to AX25Net IRC. 73!` | text | message of the day (\n between lines) |
| `password` | (empty) | text | server password (PASS) for IRC clients (empty: none; chat-mode stations are not asked) |
| `channels` | `#ax25` | text | channels that always exist, comma-separated |
| `default_channel` | `#ax25` | text | the channel chat-mode stations join first (empty: none) |
| `max_users` | `64` | 1 to 100000 | users on the network seen from here |
| `max_channels` | `10` | 1 to 1000 | channels one user may be in |
| `nick_length` | `16` | 9 to 64 | longest nick |
| `topic_length` | `300` | 10 to 1000 | longest topic |
| `ping_seconds` | `120` | 10 to 3600 | idle TCP clients are pinged after this, dropped after twice (none over the air) |
| `link` | `yes` | yes / no | join channels with the IRC servers of peers whose irc = yes |

#### `[link]` - Peer links (station to station)

| Key | Default | Values | Meaning |
|---|---|---|---|
| `ssid` | `1` | -1 to 15 | SSID peer stations link to (-1: no peer links) |
| `accept_unknown` | `no` | yes / no | accept links from stations not listed as [peer.NAME] |

#### `[ip]` - IP over AX.25

| Key | Default | Values | Meaning |
|---|---|---|---|
| `enabled` | `no` | yes / no | IPv4 over AX.25 (UI frames, PID 0xCC) on a TUN interface: needs root |
| `device` | (empty) | text | interface name (Linux: ax0 by default; macOS: utunN, empty = the next free) |
| `address` | `44.0.0.1` | text | this station's IPv4 address |
| `netmask` | `255.255.255.0` | text | the radio network's netmask |
| `mtu` | `256` | 68 to 1500 | largest IP packet (one UI frame) |
| `via` | (empty) | text | transport for packets (empty: every KISS transport that is up) |
| `routes` | (empty) | text | NET/BITS=CALL[@transport], comma-separated (44.0.0.2/32=W1AW) |
| `configure` | `yes` | yes / no | give the interface its address with ip / ifconfig |

#### `[transport.NAME]` - A way to the air: [transport.NAME]

| Key | Default | Values | Meaning |
|---|---|---|---|
| `type` | `kiss-tcp` | kiss-tcp, kiss-serial, kiss-mem, vara | kiss-tcp (SpeedX, Direwolf, VARA's KISS port), kiss-serial (a TNC, a pty), kiss-mem (in-process test channel), vara (VARA HF/FM host interface) |
| `enabled` | `yes` | yes / no | use this transport |
| `host` | `127.0.0.1` | text | kiss-tcp, vara: the TNC's or modem's address |
| `port` | `8001` | 1 to 65535 | kiss-tcp: KISS port (SpeedX, Direwolf 8001); vara: command port (8300) |
| `data_port` | `0` | 0 to 65535 | vara: data port (0: port + 1) |
| `device` | `/dev/ttyUSB0` | text | kiss-serial: serial port or pseudo-terminal (/tmp/speedx-kiss) |
| `baud` | `9600` | 300 to 4000000 | kiss-serial: line speed |
| `channel` | `air` | text | kiss-mem: channel name (stacks on one name hear each other) |
| `loss` | `0` | 0 to 90 | kiss-mem: percent of frames lost (tests) |
| `kiss_port` | `0` | 0 to 15 | KISS port (multi-port TNCs) |
| `mtu` | `128` | 16 to 2048 | AX.25: largest I-frame information field (bytes) |
| `window` | `3` | 1 to 7 | AX.25: I-frames in flight (K) |
| `t1` | `3000` | 100 to 600000 | AX.25: retry timer, ms (grows with window x mtu / link_baud) |
| `t2` | `200` | 0 to 60000 | AX.25: acknowledgement delay, ms |
| `t3` | `60000` | 1000 to 3600000 | AX.25: idle link check, ms |
| `n2` | `10` | 1 to 100 | AX.25: retries before the link fails |
| `txdelay` | `300` | 0 to 2550 | KISS TX delay, ms (also the wait after hearing a frame before answering) |
| `persist` | `63` | 0 to 255 | KISS persistence (p = (P+1)/256) |
| `slottime` | `100` | 0 to 2550 | KISS slot time, ms |
| `link_baud` | `1200` | 50 to 10000000 | the radio's bit rate (for T1) |
| `digis` | (empty) | text | digipeater path for sessions, comma-separated (RELAY,WIDE1-1) |
| `retry` | `5` | 1 to 3600 | seconds between reconnects while the TNC or modem is away |
| `bandwidth` | `2300` | text | vara HF: 500, 2300 or 2750 (empty: not sent, VARA FM) |
| `vara_listen` | `yes` | yes / no | vara: answer calls (LISTEN ON) |
| `connect_timeout` | `120` | 5 to 3600 | vara: seconds a call may take |
| `vara_init` | (empty) | text | vara: more commands after MYCALL, separated by ; (COMPRESSION OFF; CHAT OFF) |

#### `[service.NAME]` - Gateway: an SSID to a local TCP service: [service.NAME]

| Key | Default | Values | Meaning |
|---|---|---|---|
| `enabled` | `yes` | yes / no | offer this service |
| `ssid` | `7` | -1 to 15 | SSID stations connect to (-1: by name only) |
| `target` | `127.0.0.1:23` | text | the local TCP service (host:port) |
| `banner` | (empty) | text | a line sent to the station first (empty: none) |
| `description` | (empty) | text | shown by the node's S list |
| `by_name` | `yes` | yes / no | the node prompt (C NAME) and peer links may open it by name |

#### `[forward.NAME]` - Forward: a local TCP port to a remote service: [forward.NAME]

| Key | Default | Values | Meaning |
|---|---|---|---|
| `enabled` | `yes` | yes / no | use this forward |
| `listen` | `127.0.0.1:2323` | text | local address:port; each connection becomes a session |
| `remote` | (empty) | text | the station's service (W1AW-7) ... |
| `via` | (empty) | text | ... on this transport (empty: the first up) |
| `peer` | (empty) | text | or: a peer link's name ... |
| `service` | (empty) | text | ... and the service at that peer (by name) |

#### `[peer.NAME]` - A peer station to link with: [peer.NAME]

| Key | Default | Values | Meaning |
|---|---|---|---|
| `enabled` | `yes` | yes / no | use this peer |
| `call` | (empty) | text | the peer's link address (its callsign and link SSID: W1AW-1) |
| `via` | (empty) | text | transport (empty: the first up) |
| `dial` | `yes` | yes / no | we call it (no: we wait for its call) |
| `retry` | `30` | 1 to 86400 | seconds between calls while the link is down |
| `irc` | `yes` | yes / no | relay IRC over this link (with [irc] link = yes) |

## Tests

`make test` runs every test and `check-no-render`; each test prints PASS / FAIL lines and
a count (no test framework). The radio is simulated by an in-process KISS channel (with
optional loss), by the KISS hub (KISS over TCP, as separate programs), and — optionally —
by SpeedX's link engines.

| Test | Checks | What |
|---|---|---|
| `test_kiss` | 14 | KISS framing (escapes, split reads, noise, ports, commands); the KISS hub |
| `test_ax25` | 24 | sessions between stacks in memory (6 kB echoed, five sessions at once, both ways, closing from either end, nobody answering, 20 % frame loss) and over KISS TCP through the hub (the TNC going away and coming back) |
| `test_host` | 35 | the host API through to a remote TCP service; typed-ahead data; the node prompt; forwards; peer links and their channels; LISTEN; UI frames and the monitor; STATUS |
| `test_irc` | 64 | IRC with scripted clients: registration, channels, messages, TOPIC, MODE, WHO, WHOIS, KICK, AWAY, password …; chat mode and IRC over AX.25; two linked servers (relay, nick aliases, link loss) |
| `test_settings` | 27 | the INI round trip (every key), assignments, strict errors |
| `test_vara` | 15 | the VARA host protocol against a fake VARA pair: MYCALL, CONNECT, data, BUFFER, one at a time, DISCONNECT, no answer, the modem going away |
| `test_serial` | 8 | kiss-serial on a pseudo-terminal pair, AX25Toolkit as the other station: KISS parameters, calls both ways |
| `test_ip` | 12 | routes; IPv4 packets through UI frames PID 0xCC between two stations (socket pairs as the interfaces) |
| `test_tui` | 21 | the TUI offscreen (Graphicx TestScreen): every page, a field for every key, add a section, Apply and save |
| `test_process` | 10 | three real processes (`ax25net hub` and two `ax25net run`): a session across them, linked IRC, a clean SIGTERM |
| `test_speedx` (optional) | 7 | `make test-speedx` (SpeedX built in `../SpeedX`, or `SPEEDX=path`): two stations on two SpeedX KISS TNCs over a simulated channel — a gateway session with 1 kB both ways, chat-mode IRC |

## Documents

* [docs/PROTOCOLS.md](docs/PROTOCOLS.md) — the host API, the node prompt, peer links, the
  IRC server link, IRC over the air, VARA as used, IP over AX.25, the KISS hub.
* [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — layers, the loop, streams, ownership,
  files.
* [spec.md](spec.md) — the repository's specification: decisions, requirements,
  evidence, open problems, plan, changelog.

## Licence

[MIT](LICENSE). AX25Toolkit and Graphicx are MIT too.
