# AX25Net — specification (spec-driven development)

What this repository is, what was decided, what is proven and what is open. Updated
with every change.

### Changelog

| Date | Change |
|---|---|
| 2026-12-02 | **Repository** (Gustavo: "add the AX25 API, use the AX25ToolKit and feel free to change it"; "TCP/IP server and client and also a peer to peer"; "a local tcp/ip service so other applications can connect"; "an IRC server so other peers can connect into it and talk to each other"; "The IRC server inside the new transport must be fully configurable via INI and via TUI"; "also have a serial ax25 connection, so we can also connect a KISS enable device"; "multi peer so we can have multiple connections over ax25"): MIT, strict C++11, submodules AX25Toolkit and Graphicx, Makefile. |

## 0. Decisions

| # | Decision |
|---|---|
| D1 | **Strict C++11, no third-party libraries**, Linux and macOS, MIT. The only code from elsewhere is the owner's own MIT submodules: AX25Toolkit and Graphicx. |
| D2 | **AX.25 is AX25Toolkit's**, not reimplemented (`ax25::Kiss`, `Router`, `Connection`). What AX25Net needed was added there, in its repository, with its tests (L1-L11), and the submodule points at that commit. |
| D3 | **One event loop, no threads in the stack** (`axn::Loop`: poll(2), millisecond timers, `post`). Everything is non-blocking; AX25Toolkit's Router is polled from the loop. The TUI is the only other thread and locks the loop's mutex (held only while callbacks run). |

## 1. Files and build

| Path | Contents |
|---|---|
| `external/AX25Toolkit`, `external/Graphicx` | submodules: AX.25 and KISS; the TUI's widgets |
| `Makefile` | `make`, `make test`, `make install`, `make check-no-render` |


## 2. Requirements

| # | Requirement | Status |
|---|---|---|
| R1 | The AX.25 API from AX25Toolkit, changed where needed | to do |
| R2 | TCP/IP server, client and peer to peer | to do |
| R3 | A local TCP service other applications connect to | to do |
| R4 | An IRC server peers connect to and talk; RFC 1459 / 2812 core; linking across stations | to do |
| R5 | The IRC server fully configurable via INI and TUI | to do |
| R6 | Transports: KISS over TCP (SpeedX, Direwolf, VARA KISS), KISS serial, VARA host interface | to do |
| R7 | Many simultaneous sessions, several transports at once | to do |
| R8 | TUI (transports, sessions, IRC, every setting, log) and a headless daemon | to do |
| R9 | IP over AX.25 (TUN / utun), optional, privileged | to do |
| R10 | Linux and macOS | to do |
| R11 | spec.md (SDD) and a full README with docs/, updated with every change | to do |

## 3. Evidence

Nothing yet: no code.


## 4. Open problems

None yet.


## 5. Plan

Linux build and test (P1) → on the air with SpeedX between two stations (P3) → back-pressure
toward slow links (P5) → AGW-compatible host port (P6) → IP: ARP and root runs (P2) →
NET/ROM-style routing between peer links.
