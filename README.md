# AX25Net

An AX.25 / TCP-IP / IRC network stack for amateur radio. Strict C++11, no third-party
libraries, Linux and macOS, MIT licence.

AX.25 through [AX25Toolkit](https://github.com/solariun/AX25Toolkit) on KISS TNCs (TCP,
serial) and VARA; a local TCP host API for other programs; a gateway between the air and
local TCP services, and the other way; peer-to-peer links between stations; an IRC server
reachable locally and over the air, linked across stations; IP over AX.25; a terminal
interface (Graphicx) and a daemon.

## Status

The stack is built as a library (`make build/lib/libax25net.a`): the event loop and TCP
(`src/core`), the transports — KISS over TCP, KISS on a serial port, VARA's host
interface — and the sessions (`src/stack`), the host API, gateway, node prompt and peer
links (`src/services`), the IRC server (`src/irc`) and IP over AX.25 (`src/ip`). The
`ax25net` program, its settings, the TUI and the tests come next. See [spec.md](spec.md).

```bash
git clone --recursive https://github.com/solariun/AX25Net.git
```

## Licence

[MIT](LICENSE).
