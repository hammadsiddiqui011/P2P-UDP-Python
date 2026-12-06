# Test and Demo Plan: 4 Laptops

One peer runs on each laptop. The laptops are called **A, B, C, D**.
Every test below matches one requirement of the assignment. Tick each box
during the practice run; keep screenshots of the outputs for the report.

## 0. Setup (once, on every laptop)

1. **Same network.** Connect all 4 laptops to the same Wi-Fi, router or
   phone hotspot. Campus Wi-Fi often blocks traffic between laptops
   ("client isolation"); a phone hotspot is the safest choice.
2. **Get the code and build it** (see README, section Build).

   ```
   git clone https://github.com/hammadsiddiqui011/P2P-UDP-Python.git
   cd P2P-UDP-Python
   make
   ```
   (or `git pull` and `make` if already cloned). On Windows with Visual
   Studio run `build.bat` from "x64 Native Tools Command Prompt for VS"
   instead of `make`.

   In the tables below, `p2p_peer` means `build\p2p_peer.exe` on Windows
   and `./build/p2p_peer` on Linux/macOS.
3. **Open the firewall** for UDP 5001-5010.
   - Windows (PowerShell as Administrator):
     ```
     New-NetFirewallRule -DisplayName "P2P-UDP" -Direction Inbound -Protocol UDP -LocalPort 5001-5010 -Action Allow
     ```
     Also set the Wi-Fi network to **Private** (Settings > Network > Wi-Fi > the network > Private).
     If Windows asks "Allow p2p_peer.exe to communicate", tick Private and allow.
   - Linux: `sudo ufw allow 5001:5010/udp` (if ufw is on).
   - macOS: allow p2p_peer when asked.
4. **Run it natively, not in WSL.** WSL 2 has its own hidden network and
   cannot see the other laptops. On Windows build and run the `.exe` from
   PowerShell / cmd.
5. **Make the test files** (at least 2 MB). On laptop A:

   Windows (PowerShell):
   ```
   $b = New-Object byte[] (3MB); (New-Object Random).NextBytes($b); [IO.File]::WriteAllBytes("$PWD\fileA.bin", $b)
   ```
   ```
   $b = New-Object byte[] (20MB); (New-Object Random).NextBytes($b); [IO.File]::WriteAllBytes("$PWD\big.bin", $b)
   ```
   Linux/macOS:
   ```
   head -c 3145728 /dev/urandom > fileA.bin
   head -c 20971520 /dev/urandom > big.bin
   ```
   On laptop B make `fileB.bin` the same way (3 MB). Any real file (PDF,
   video, zip) up to about 25 MB also works.
6. Write down each laptop's IP (shown when the peer starts, or `ipconfig` /
   `ip addr`).

## 1. Peer discovery and membership (no server)

| Step | Laptop | Do | Expected |
|---|---|---|---|
| 1.1 | A, B, C | `p2p_peer 5001` | each prints `Reliable UDP Peer started: <ip>:5001` |
| 1.2 | all | wait 2-4 s | each prints `Peer <ip>:5001 is now active.` for the other two |
| 1.3 | A, B, C | `/peers` | each lists the other 2 peers |

- [ ] Peers found each other with no server and no fixed address typed in.

**If peers do not see each other:** check the firewall (step 0.3) and that
all are on the same network. If broadcast is blocked, start B, C and D with
`p2p_peer 5001 --join <A's ip>:5001` (section 9).

## 2. Detecting a peer joining

| Step | Laptop | Do | Expected |
|---|---|---|---|
| 2.1 | D | `p2p_peer 5001` | D prints 3 `is now active` lines |
| 2.2 | A, B, C | (watch) | each prints `Peer <D>:5001 is now active.` |
| 2.3 | all | `/peers` | every laptop lists the 3 others |

- [ ] Join detected on every peer.

## 3. Group chat: in order, no duplicates

| Step | Laptop | Do | Expected |
|---|---|---|---|
| 3.1 | A | type `hello 1`, `hello 2`, `hello 3` quickly | B, C, D show `[Peer <A>, seq=1]: hello 1` ... `seq=3` in order |
| 3.2 | B and C | type messages at the same time | every laptop shows each sender's messages in that sender's order |
| 3.3 | A | (watch) | `ACK received from Peer ... for seq=N` for each peer |

- [ ] Every message arrived once, in order.

## 4. Reliability over UDP when packets are lost

Restart all 4 peers with simulated loss (20% of received packets are dropped):

```
p2p_peer 5001 --loss 0.2
```

| Step | Laptop | Do | Expected |
|---|---|---|---|
| 4.1 | A | type 10 short messages | A prints `Retransmitting to Peer ...: seq=N, attempt=2` lines |
| 4.2 | B, C, D | (watch) | all 10 messages appear, seq 1..10, in order, no duplicates |

- [ ] Lost packets were retransmitted; order and no-duplicates still hold.

Restart all peers **without** `--loss` before section 5.

## 5. Distributed file storage

| Step | Laptop | Do | Expected |
|---|---|---|---|
| 5.1 | A | `/share fileA.bin` | `Shared fileA.bin: 48 chunks, announced to 3 peer(s), sent ... chunk copies.` |
| 5.2 | B, C, D | (watch) | `New shared file: fileA.bin ...` then `Stored all N of my chunks of fileA.bin (SHA-256 checked).` |
| 5.3 | B | `/share fileB.bin` | same as 5.1 for fileB.bin (second file, from a second peer) |
| 5.4 | any | `/files` | both files; each peer stores about half of the chunks of each file |
| 5.5 | each | open folder `storage_5001` | only part of the chunks (`fileA.bin.chunk0`, ...) - **no laptop has all chunks** |

- [ ] 2 files of 2 MB or more shared.
- [ ] Every chunk on 2 peers (`/files` counts add up to 2 x number of chunks).
- [ ] No peer holds a whole file.

## 6. Multi-source download with integrity check

| Step | Laptop | Do | Expected |
|---|---|---|---|
| 6.1 | C | `/get fileA.bin` | `Downloaded fileA.bin in X s, SHA-256 OK.` |
| 6.2 | C | (read) | `Chunks asked from peers: {A: .., B: .., D: ..}` - **more than one peer** |
| 6.3 | C | compare hashes | the hash of `downloads_5001/fileA.bin` equals the hash of `fileA.bin` on laptop A |

Hash commands: Windows `Get-FileHash downloads_5001\fileA.bin`,
Linux `sha256sum`, macOS `shasum -a 256`.

- [ ] Chunks came from at least 2 peers in parallel.
- [ ] File is identical (SHA-256).

## 7. Detecting a peer leaving and crashing

| Step | Laptop | Do | Expected |
|---|---|---|---|
| 7.1 | D | `/quit` | A, B, C print `Peer <D>:5001 left the group.` at once |
| 7.2 | D | start again: `p2p_peer 5001` | others print `is now active` again |
| 7.3 | D | **close the terminal window** (do not type /quit) | after about 6 s A, B, C print `Peer <D>:5001 inactive (timeout).` |

Note: Ctrl+C counts as a normal exit (it sends LEAVE). For a crash, close
the window, end the task in Task Manager, or turn Wi-Fi off.

- [ ] Leave detected (LEAVE message).
- [ ] Crash detected (heartbeat timeout).

## 8. Fault tolerance: a peer is terminated during a download (main demo)

All 4 peers running. A shares the 20 MB file so the download takes a few seconds:

| Step | Laptop | Do | Expected |
|---|---|---|---|
| 8.1 | A | `/share big.bin` | `Shared big.bin: 320 chunks ...` (wait for it) |
| 8.2 | C | `/get big.bin` | download starts |
| 8.3 | B | **right after C presses Enter**, close B's window | - |
| 8.4 | C | (watch) | `Peer <B> is down, could not finish chunk N, asking peer <X> instead.` lines |
| 8.5 | C | (watch) | `Downloaded big.bin in X s, SHA-256 OK.` and `holder switches: N` with N > 0 |

The download is fast on a good network. If it finishes before B is closed,
repeat with C started as `p2p_peer 5001 --loss 0.2`, which slows the
download down, or close B first and type `/get` straight after.

- [ ] Download finished, file correct, with holder switches > 0.

## 9. Bootstrap peer not needed after joining (if broadcast is blocked)

| Step | Laptop | Do | Expected |
|---|---|---|---|
| 9.1 | A | `p2p_peer 5001 --no-broadcast` | - |
| 9.2 | B, C, D | `p2p_peer 5001 --no-broadcast --join <A's ip>:5001` | all 4 see each other (`/peers`) |
| 9.3 | A | `/quit` | B, C, D print `left the group` |
| 9.4 | B | type a chat message | C and D still get it; `/peers` on B, C, D lists each other |

- [ ] The group keeps working after the bootstrap peer leaves.

## 10. File availability at joining

| Step | Laptop | Do | Expected |
|---|---|---|---|
| 10.1 | D | `/quit`, delete D's `storage_5001` folder | - |
| 10.2 | A or B | share a new file (or use fileA/fileB shared earlier) | A, B, C store the chunks |
| 10.3 | D | `p2p_peer 5001` | `New shared file: ...` for every shared file, without asking |
| 10.4 | D | (wait 5-10 s) | `I am peer k of 4: fetching my share of ...` then `Took my share of ...: stored N chunks (SHA-256 checked), sent HAVE_CHUNK to 3 peer(s).` |
| 10.5 | D | `/files` | D is listed as storing chunks |
| 10.6 | D | `/get fileB.bin` | `Downloaded ... SHA-256 OK.` |

- [ ] New peer got the file list and took over its share.

## 11. Measurements for the report

Every finished download adds a line to `results_5001.csv` on the downloading
laptop. Run each case 3 times and collect the CSV files afterwards.

| Graph | Runs |
|---|---|
| Download time vs file size | `/get` of 3 MB, 10 MB and 20 MB files |
| Download time vs packet loss | downloader started with `--loss 0`, `0.05`, `0.1`, `0.2` |
| Download time vs number of peers | same 10 MB file with 3 and 4 peers running |
| Download time with and without a crash | section 8 with and without closing B |
| Chat retransmissions vs loss | count `Retransmitting` lines for 10 messages at each loss value |

Reference numbers measured with 4 peers on one computer:

| Case | Result |
|---|---|
| 2.5 MB download, no loss | about 2.4 s |
| 2.5 MB download, a holder crashed | 7.5 s (6 s crash detection), 7-13 chunks switched, file identical |
| 20 MB share / download, no loss | 7.5 s / 5.6 s |
| 2.1 MB share / download, 5% loss on every peer | 32 s / 6.7 s |
| 2.1 MB share / download, 20% loss on every peer | 80 s / 14 s, file identical |
| 30 chat messages, 20% loss on every peer | all delivered in order, 44 retransmissions, 0 failures |

## Troubleshooting

| Problem | Fix |
|---|---|
| Peers do not see each other | Same network? Firewall rule added? Network set to Private? Try `--join <ip>:5001` |
| Peer id shows `127.0.0.1` or a wrong IP (e.g. 172.x of VirtualBox/VPN) | Start with `--ip <real Wi-Fi IP>` |
| `Network error: ... address already in use` | Another peer already runs on port 5001 on this laptop; use 5002 |
| `Unknown file: ...` | Use the exact name shown by `/files` |
| `make: g++: not found` / `cl.exe not found` | Install a C++17 compiler (README, Requirements), or run `build.bat` from the VS Native Tools prompt |
| Running on one laptop only | `p2p_peer 5001 --local`, `p2p_peer 5002 --local`, ... in separate windows |
