
# Decentralized P2P Group Chat and File Sharing Using UDP

A group chat and file-sharing application with **no central server and no
central storage**. Every peer is both client and server. All traffic is UDP;
reliability (ACK, retransmission, ordering, duplicate removal) is built on
top of it. The full message format is in [PROTOCOL.md](PROTOCOL.md).

## Features

| Requirement | How it is done |
|---|---|
| Peer discovery and membership | LAN broadcast of JOIN (or a bootstrap peer with `--join`), WELCOME with the member list, HEARTBEAT every 2 s, crash after 6 s of silence, LEAVE on `/quit` |
| Group chat | Per-sender sequence numbers, ACK + retransmission, reorder buffer, duplicate removal |
| Reliable transfer over UDP | Two streams (0 = chat, 1 = files), each with its own seq numbers and ACK table |
| Distributed storage | Files cut into 64 KB chunks; chunk `i` is stored on members `i mod n` and `(i+1) mod n`, so every chunk has 2 copies and no peer has the whole file |
| File availability at joining | Every peer sends a new member the list of shared files; the new member fetches its share and announces it with HAVE_CHUNK |
| Multi-source download | Each chunk is requested from a random holder, so chunks come from several peers in parallel; SHA-256 check per chunk and per file |
| Fault tolerance | If a holder leaves, crashes, stops sending or sends a bad chunk, the chunk is requested from the other holder |

## Requirements

- A C++17 compiler. Any of these works:
  - Linux / macOS / WSL: `g++` 8+ or `clang++` 7+ with `make` (or CMake 3.16+)
  - Windows: Visual Studio 2019/2022 with the "Desktop development with C++"
    workload, or MinGW-w64 (g++ 8+ with POSIX threads)
- No external libraries (JSON, SHA-256 and Base64 are part of the project).
- All laptops on the **same network** (same Wi-Fi, router or phone hotspot).
- UDP ports **5001-5010** allowed through the firewall.

## Build

Linux / macOS / WSL / MinGW:

```
make
```

With CMake (any platform):

```
cmake -S . -B build
cmake --build build --config Release
```

Windows with Visual Studio: open **x64 Native Tools Command Prompt for VS**
in the project folder and run:

```
build.bat
```

All programs are written to `build/`. `make test` (or `ctest --test-dir build`)
runs the protocol test.

## Run

On each laptop (one peer per laptop):

```
./build/p2p_peer 5001
```

On Windows: `build\p2p_peer.exe 5001`

The first line shows the peer id, e.g. `Reliable UDP Peer started: 192.168.1.5:5001`.

Options:

| Option | Use |
|---|---|
| `--join 192.168.1.5:5001` | Join through a running peer when the network blocks broadcast |
| `--no-broadcast` | Find peers only through `--join` |
| `--ip 192.168.1.5` | Set my own IP when the laptop has several network cards (VPN, VirtualBox) |
| `--loss 0.1` | Test mode: drop 10% of received packets to show retransmission |
| `--local` | Several peers on one computer (127.0.0.1), e.g. `./build/p2p_peer 5002 --local` |

Commands inside the program:

| Command | Action |
|---|---|
| any text | send a chat message to the group |
| `/peers` | list active peers |
| `/share <file>` | share a file (cut into chunks and stored on the peers) |
| `/files` | list shared files and how many chunks each peer stores |
| `/get <file>` | download a shared file into `downloads_<port>/` |
| `/quit` | leave the group |

Each peer keeps its chunks in `storage_<port>/` and writes one line per
finished download to `results_<port>.csv` (time, size, seconds, Mbit/s,
sources, holder switches, loss) for the measurements.

## Code structure

The program is split into modules (one class per job), all in namespace `p2p`.

| Module | Class | Job |
|---|---|---|
| `src/common/` | `Json` | JSON value, parser and writer (same text as the wire format needs) |
| | `Sha256`, `Base64` | Chunk and file hashes; binary data inside JSON |
| | `Console`, `Clock`, `Random`, `Files` | Thread-safe output, timing, random ids, file helpers |
| `src/net/` | `Address` | `ip:port` peer ids, finding my own IP |
| | `UdpSocket`, `NetworkSession` | UDP socket for Windows (Winsock) and Linux/macOS (BSD sockets) |
| `src/protocol/` | `PacketCodec`, `Packet`, `MessageType` | 14-byte header, packing and checking packets |
| `src/peer/` | `Config` | Command-line options |
| | `Identity` | My peer id and random session |
| | `Membership` | Active peers, join order, heartbeat timeout |
| | `ChatService` | Reliable ordered chat: seq numbers, ACK, retransmission, reorder buffer, duplicates |
| | `FileInfo` | File description, chunk placement rule, safe names |
| | `FileSharing` | Sharing, storing, multi-source download, fault tolerance, new-peer share, CSV results |
| | `PeerNode` | Ties everything together: receive thread, maintenance thread, command loop |
| `src/main.cpp` | - | Starts a peer, handles Ctrl+C (sends LEAVE) |

## Files

| File | Content |
|---|---|
| `src/` | The peer program (see above) |
| `PROTOCOL.md` | Protocol specification |
| `DEMO_TEST_PLAN.md` | Step-by-step test on 4 laptops, one test per requirement |
| `tests/protocol_test.cpp` | Checks header bytes, JSON text, SHA-256, Base64 and placement |
| `tests/` (other) | Early experiments with UDP reliability and ordering (`ordering_demo`, `udp_ordering_test`, `reliable_demo`) |
| `tools/` | Earlier single-step experiments: `sender`/`receiver`, `file_chunks`, `file_manifest`, `file_reassemble`, `verify_chunks`, `distribute_chunks`, `verify_replicas`, `udp_chunk_transfer` |
| `Makefile`, `CMakeLists.txt`, `build.bat` | Build files |
