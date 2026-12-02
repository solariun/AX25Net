# AX25Net

An AX.25 / TCP-IP / IRC network stack for amateur radio. Strict C++11, no third-party
libraries, Linux and macOS, MIT licence.

AX.25 through [AX25Toolkit](https://github.com/solariun/AX25Toolkit) on KISS TNCs (TCP,
serial) and VARA; a local TCP host API for other programs; a gateway between the air and
local TCP services, and the other way; peer-to-peer links between stations; an IRC server
reachable locally and over the air, linked across stations; IP over AX.25; a terminal
interface (Graphicx) and a daemon.

## Build

```bash
git clone --recursive https://github.com/solariun/AX25Net.git
```

```bash
cd AX25Net && make && make test
```

`bin/ax25net run` (the daemon), `ax25net tui`, `ax25net config` (the settings: every
key), `ax25net keys` (what each key means), `ax25net hub` (a pretend radio channel on
KISS TCP). Settings: `~/.config/ax25net/ax25net.ini` (`--config`, `--set
section.key=value`, `--save`); `etc/ax25net.example.ini` has every key. The full manual
comes with the next change; see [spec.md](spec.md).

## Licence

[MIT](LICENSE).
