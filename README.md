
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

- Python 3.8 or newer. No extra packages.
- All laptops on the **same network** (same Wi-Fi, router or phone hotspot).
- UDP ports **5001-5010** allowed through the firewall.

## Run

On each laptop (one peer per laptop):

```
python peer.py 5001
```

The first line shows the peer id, e.g. `Reliable UDP Peer started: 192.168.1.5:5001`.

Options:

| Option | Use |
|---|---|
| `--join 192.168.1.5:5001` | Join through a running peer when the network blocks broadcast |
| `--no-broadcast` | Find peers only through `--join` |
| `--ip 192.168.1.5` | Set my own IP when the laptop has several network cards (VPN, VirtualBox) |
| `--loss 0.1` | Test mode: drop 10% of received packets to show retransmission |
| `--local` | Several peers on one computer (127.0.0.1), e.g. `python peer.py 5002 --local` |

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

## Files

| File | Content |
|---|---|
| `peer.py` | Main program: discovery, membership, heartbeats, reliable ordered chat |
| `file_sharing.py` | Chunks, placement, storing, multi-source download, fault tolerance, new-peer share |
| `protocol.py` | 14-byte header, packing and checking packets |
| `PROTOCOL.md` | Protocol specification |
| `DEMO_TEST_PLAN.md` | Step-by-step test on 4 laptops, one test per requirement |
| `tests/` | Early experiments with UDP reliability and ordering |
| other `.py` files | Earlier single-step experiments (chunking, manifest, reassembly) |
