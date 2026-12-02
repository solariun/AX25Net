# AX25Net — protocols

Every protocol AX25Net speaks that is its own, and how it uses the ones it does not own.
The code is the reference implementation; the tests named in each section exercise it.

| § | Protocol | Where | Who uses it |
|---|---|---|---|
| 1 | Host API | local TCP, default `127.0.0.1:8100` | programs on the same machine |
| 2 | Node prompt | AX.25 / VARA, the plain callsign | people with a packet terminal |
| 3 | Peer link | one AX.25 / VARA session between two stations, SSID 1 | AX25Net to AX25Net |
| 4 | IRC server link | a channel of a peer link, service `irc-link` | AX25Net IRC to AX25Net IRC |
| 5 | IRC over the air (chat mode) | AX.25 / VARA, SSID 6 | people with a packet terminal |
| 6 | VARA host interface (as used) | VARA's TCP ports 8300 / 8301 | AX25Net to a VARA modem |
| 7 | IP over AX.25 | UI frames, PID 0xCC | the kernel's IP stack, through TUN / utun |
| 8 | KISS hub | TCP | KISS programs on one machine (a pretend radio) |

Line ends: AX25Net reads a line ended by CR, LF or CR LF (a CR LF counts once). It
writes CR LF on TCP (host API, IRC protocol) and CR alone to packet terminals (node
prompt, chat mode), as packet terminals expect.

---

## 1. Host API

A TCP connection to the host API (`[host] listen`) starts in **command mode**. The stack
greets with one line:

```
AX25NET/1 N0CALL ready (HELP for commands)
```

Commands are words, not case-sensitive, one per line. Every answer is a line starting
with `OK` or `ERR` (STATUS and MONITOR add lines of their own before / between them).

| Command | Answer | Meaning |
|---|---|---|
| `CONNECT <CALL[-SSID]> [VIA <transport>]` | `OK CONNECTED <CALL> <transport>` or `ERR <why>` | a session to a station; `VIA` picks the transport, else the first that is up. `C` is short for it. |
| `OPEN <peer> <service>` | `OK CONNECTED <peer-call> peer <peer>` or `ERR <why>` | a channel to a named service at a peer (§3) |
| `LISTEN <SSID>` | `OK LISTENING <CALL-SSID>`, later `CONNECTED <REMOTE> <transport>` | wait for one station to call that SSID (1-15) of our callsign; several clients may wait on one SSID, each call goes to the first |
| `UI <transport\|*> <DEST> <text>` | `OK` or `ERR` | a UI frame, PID F0, on one KISS transport or on all (`*`) |
| `MONITOR ON\|OFF` | `OK MONITOR ON` | from then on, in command mode: `MON <transport> RX\|TX <frame>` for every frame, `UI <transport> <SRC> <DEST> <PID> <text>` for every UI frame heard |
| `STATUS` | `TRANSPORT ...`, `SESSION ...`, `PEER ...` lines, then `OK` | what the stack is doing |
| `MYCALL` | `OK <CALL>` | |
| `HELP` | `OK commands:` and the list | |
| `QUIT` (or `BYE`) | `OK 73`, then the connection closes | |

After `OK CONNECTED` (or `CONNECTED` for a `LISTEN`) the TCP connection **is the session's
byte stream**, both ways, unchanged (no line-end translation). Closing the TCP connection
closes the session (after the data already given is delivered); the session ending closes
the TCP connection (after what it delivered is written). Lines typed after `CONNECT`
before the answer are kept and sent once the session is up (each ended by CR).

Status lines:

```
TRANSPORT <name> <type> <endpoint> <state...>
SESSION <via> <local> <remote> <connecting|connected|closing> <service>
PEER <name> <call> <down|dialling|hello|up> <channels>
```

Example (`nc 127.0.0.1 8100`):

```
AX25NET/1 W1AW ready (HELP for commands)
CONNECT N0CALL-7
OK CONNECTED N0CALL-7 radio
... the BBS behind N0CALL-7 ...
```

The host API sends with your callsign: keep it on 127.0.0.1 (the default). It has no
password (spec.md P6). Tests: `tests/test_host.cpp`, `tests/test_process.cpp`.

---

## 2. Node prompt

A station that connects to the plain callsign (no service on SSID 0) gets the node:

```
AX25Net node N0CALL
Services:
  echo       N0CALL-7   echoes what you send
  irc        N0CALL-6   IRC chat (n0call.ax25net)
Commands: S services, C <service> connect, I info, B bye
N0CALL> c irc
*** connected to irc
```

`S` (or `H`, `?`) lists the services, `C <name>` hands the session to that service (as if
the station had called its SSID; services without an SSID too), `I` shows `[node] info`
(else the station description), `B` (or `Q`) says 73 and disconnects. The greeting is
`[node] greeting`. Test: `tests/test_host.cpp`.

---

## 3. Peer link

Two AX25Net stations keep one session between them (the side with `dial = yes` calls the
other's link SSID, `[link] ssid`, default 1; it calls again every `retry` seconds while
the link is down). Over that one session run any number of **channels**, each a byte
stream to a named service at the other end — so many TCP connections, chats and the IRC
link share one radio session.

Every message is a frame:

```
+--------+----------------+----------------+---------------+
| type 1 | channel 2 (BE) | length 2 (BE)  | payload ...   |
+--------+----------------+----------------+---------------+
```

| Type | Channel | Payload | Meaning |
|---|---|---|---|
| `H` | 0 | `AX25NET/1 <CALL> <peer-name>` | hello; the caller sends it when the session is up, the called side answers with its own; then the link is up |
| `O` | new | the service name | open a channel to that service |
| `A` | that | — | accepted (the service has it) |
| `R` | that | the reason | refused (no such service) |
| `D` | that | up to 256 bytes | data |
| `C` | that | — | closed (by either side; earlier data is delivered first: the session is in order) |

The caller numbers its channels 1, 3, 5 …, the called side 2, 4, 6 …, so both may open
channels at once. The services a channel may open are those with names: the gateway's
`[service.NAME]` with `by_name = yes`, `irc` (a chat-mode IRC user) and `irc-link` (§4).
A station accepts links only from the callsigns of its `[peer.NAME]` sections, unless
`[link] accept_unknown = yes`; a second link from the same station is refused while one
is up. Tests: `tests/test_host.cpp`, `tests/test_irc.cpp`, `tests/test_process.cpp`.

---

## 4. IRC server link

When a peer link comes up and both peers have `irc = yes` (and `[irc] link = yes`), the
side that dialled opens a channel to `irc-link`; both servers then speak this line
protocol over it (CR LF ends a line; the last parameter after ` :` may contain spaces):

| Line | Meaning |
|---|---|
| `SERVER <name> :<description>` | first line from each side |
| `UNICK <nick> <user> <host> <server> :<real name>` | a user (sent for every user at link-up, then for each that registers) |
| `NICK <old> <new>` | a nick change |
| `QUIT <nick> :<reason>` | a user left |
| `JOIN <nick> <channel>` / `PART <nick> <channel> :<reason>` | membership |
| `KICK <by> <channel> <victim> :<reason>` | |
| `PRIVMSG <from> <target> :<text>` / `NOTICE ...` | target: a channel or a nick |
| `TOPIC <by\|*> <channel> :<topic>` | `*`: set by a server (the burst) |
| `CMODE <by> <channel> <modes> [key]` | channel flags t n m s k (o and v stay on each server) |
| `AWAY <nick> :<message>` | empty: back |
| `EOB` | end of the burst |

Names: each side refers to a user by the name **its own** server gives it. A user that
arrives with a nick already taken on this side gets an alias here, `nick|1` (`|2` …); the
link translates both ways, so `PRIVMSG carol|1` on one side reaches `carol` on the
other. Everything learnt from one link is relayed to the others (never back), so a
**tree** of stations shares its channels; loops are not detected (spec.md P4). When a
link goes down, its users quit with the reason `<this server> <other server>`. Channel
messages go only to links that have members in the channel. Test: `tests/test_irc.cpp`.

---

## 5. IRC over the air

A station that connects to the IRC SSID (`[irc] ssid`, default 6), or types `C irc` at the
node prompt, is an IRC user. `[irc] ax25_mode`:

* **chat** — a person at a packet terminal. Its callsign (without SSID; with it, or
  `_2`…, when taken) is its nick, it joins `[irc] default_channel`, and:
  * a line is said in the current channel (`//text` says a line starting with `/`);
  * `/join #name` (and switches to it), `/part [#name]`, `/channel #name` (switch),
    `/msg nick text`, `/me action`, `/nick name`, `/topic [text]`, `/names [#name]`,
    `/list`, `/who #name`, `/whois nick`, `/away [text]`, `/quit [text]`, `/help`,
    `/raw IRC LINE`; any other `/COMMAND args` is sent as the IRC command;
  * what happens comes back as text: `[#ax25] <alice> hello`, `*alice* private`,
    `[#ax25] * alice waves`, `*** bob joined #ax25`, `*** on #ax25: @alice bob`.
* **irc** — an IRC client speaking the protocol over the session.
* **auto** (default) — the first line decides: `NICK`, `USER`, `PASS` or `CAP` → irc,
  anything else (an empty line will do) → chat.

Users over the air are not pinged (AX.25 checks the link itself, T3); TCP clients are.
The station's callsign is its identity, as on AX.25 itself (no password asked in chat
mode). Tests: `tests/test_irc.cpp`, `tests/speedx/test_speedx.cpp`.

---

## 6. VARA host interface (as used)

VARA HF / FM is driven through its TCP host interface: commands and replies are lines
ended by CR on the command port (`port`, default 8300), the connection's bytes on the data
port (`data_port`, default command port + 1).

| AX25Net sends | When |
|---|---|
| `MYCALL N0CALL N0CALL-6 N0CALL-1 ...` | at start and when services change: every local address, so calls to a service's SSID are answered |
| `BW2300` (`BW500`, `BW2750`) | `bandwidth`, if not empty |
| each of `vara_init` (`;`-separated) | e.g. `COMPRESSION OFF; CHAT OFF` |
| `LISTEN ON` / `LISTEN OFF` | `vara_listen` |
| `CONNECT <ours> <theirs>` | a session out |
| `DISCONNECT`, then `ABORT` after 30 s | closing; `ABORT` also when a call times out (`connect_timeout`) |

| AX25Net reads | Meaning |
|---|---|
| `CONNECTED <a> <b> [bw]` | our call answered; or a call in: the side that is not ours is the station, the one that is ours picks the service |
| `DISCONNECTED` | the connection (or the attempt) ended |
| `BUFFER <n>` | bytes VARA has not sent yet: the session's backlog |
| `BUSY ON\|OFF`, `PTT ON\|OFF` | shown in the transport's state |
| `PENDING`, `CANCELPENDING`, `OK`, `IAMALIVE`, `REGISTERED`… | ignored (`WRONG` is logged) |

VARA carries one connection at a time: a second `CONNECT` while one is up is refused.
VARA's own KISS port is a `kiss-tcp` transport like any other. Test:
`tests/test_vara.cpp` (against a fake VARA pair).

---

## 7. IP over AX.25

Datagram mode, as Linux's AX.25 and JNOS do it: every IPv4 packet the TUN interface gives
(Linux `/dev/net/tun`, `IFF_TUN | IFF_NO_PI`; macOS `utun`, with its 4-byte address
family before each packet) becomes the information field of a UI frame with PID 0xCC to
the callsign of the longest matching route (`[ip] routes`: `NET/BITS=CALL[@transport]`).
A UI frame with PID 0xCC to any SSID of our callsign becomes a packet on the interface.
Packets over `[ip] mtu` and packets without a route are dropped and counted. No ARP (PID
0xCD) and no virtual-circuit mode. Opening the interface needs root (or `CAP_NET_ADMIN`);
`configure = yes` gives it its address with `ip` (Linux) or `ifconfig` and `route`
(macOS). Test: `tests/test_ip.cpp` (with a socket pair instead of the kernel's device).

---

## 8. KISS hub

`ax25net hub --listen 127.0.0.1:8001` is a KISS-over-TCP server that behaves like one
radio channel: every KISS data frame one client sends goes, unchanged, to every other
client (never back); KISS commands (TXDELAY, P, …) are swallowed. Two `ax25net run` on
one machine, each with a `kiss-tcp` transport to the hub, talk as if on the air. Tests:
`tests/test_kiss.cpp`, `tests/test_ax25.cpp`, `tests/test_process.cpp`.
