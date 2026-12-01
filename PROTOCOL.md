# P2P-UDP Protocol Specification (version 1)

This document defines the application-layer protocol used by every peer
(`protocol.py`, `peer.py`, `file_sharing.py`). A peer written by another
member of the group that follows this document exactly can interoperate
with ours.

## 1. Transport and addressing

- Transport: UDP over IPv4.
- Host: all peers run on `127.0.0.1` (one machine, one process per peer).
- Port range: `5001` to `5010`. A peer is identified by its **port number**
  (an integer, e.g. `5003`).
- A receiver drops every datagram that does not come from `127.0.0.1`, that
  comes from its own port, or that comes from a port outside 5001-5010.
- Receive buffer: 65535 bytes.
- All multi-byte header integers are **big-endian (network byte order)**.
- Payloads are **JSON encoded in UTF-8**. Binary file data is carried inside
  JSON as a Base64 string (section 7).

## 2. Packet format

Every packet = **14-byte header** + payload.

     0        1        2        3        4                 8                 12       14
     +--------+--------+--------+--------+-----------------+-----------------+--------+---------...
     |version |  type  | flags  | stream | session (32 bit)|   seq (32 bit)  | length | payload
     +--------+--------+--------+--------+-----------------+-----------------+--------+---------...

| Field   | Size | Description |
|---------|------|-------------|
| version | 1 B  | Protocol version. Always `1`. A packet with any other version is dropped. |
| type    | 1 B  | Message type (section 3). |
| flags   | 1 B  | `1` = `RELIABLE` (the receiver must send an ACK). `0` = unreliable. No other values are used. |
| stream  | 1 B  | Logical stream: `0` = membership and chat, `1` = file sharing. |
| session | 4 B  | Random number chosen when the peer starts: the first 8 hex digits of a random UUID4, read as an unsigned 32-bit integer. A restarted peer has a new session. |
| seq     | 4 B  | Sequence number (section 4). `0` for unreliable packets that carry no sequence number. In an ACK it is the seq being acknowledged. |
| length  | 2 B  | Payload length in bytes. If it is not equal to (datagram size - 14) the packet is dropped. |
| payload | var  | JSON object in UTF-8, or empty (length 0). |

Python `struct` format: `"!BBBBIIH"`.

A packet is also dropped if its payload is not valid UTF-8 JSON.

## 3. Message types

| Code | Name          | Stream | Flags | seq field | Payload |
|------|---------------|--------|-------|-----------|---------|
| 0x01 | JOIN          | 0 | 0 | 0 | empty |
| 0x02 | WELCOME       | 0 | 0 | 0 | empty |
| 0x03 | HELLO         | - | - | - | reserved, not sent in version 1 |
| 0x04 | LEAVE         | 0 | 0 | 0 | empty |
| 0x05 | HEARTBEAT     | 0 | 0 | 0 | empty |
| 0x06 | ACK           | same as the acked packet | 0 | acked seq | stream 0: JSON (section 5.2); stream 1: empty |
| 0x10 | CHAT          | 0 | 1 | chat seq | JSON (section 5.1) |
| 0x20 | FILE_ANNOUNCE | 1 | 1 | file seq | `FileInfo` (section 6.1) |
| 0x21 | HAVE_CHUNK    | 1 | 1 | file seq | `{"file": str, "chunk": int}` |
| 0x22 | CHUNK_REQUEST | 1 | 1 | file seq | `{"file": str, "chunk": int}` |
| 0x23 | CHUNK_DATA    | 1 | 1 | file seq | `Piece` (section 7) - answer to CHUNK_REQUEST |
| 0x24 | CHUNK_ERROR   | 1 | 1 | file seq | `{"file": str, "chunk": int}` - "I do not have this chunk" |
| 0x25 | STORE_CHUNK   | 1 | 1 | file seq | `Piece` (section 7) - the receiver must store the chunk |

A receiver sends every stream-1 packet to the file-sharing part and every
stream-0 packet to the membership/chat part.

## 4. Reliability (TCP-like, without congestion control)

Both streams use positive acknowledgement with retransmission. The two streams
have **separate sequence numbers and separate ACK tables**, so a big file
transfer never mixes with chat messages.

### 4.1 Sender (both streams)

- Sequence numbers are counted **per destination peer**: the first reliable
  packet to a peer has seq `1`, the next `2`, and so on. Stream 0 counts
  only CHAT messages; stream 1 counts all file messages together.
- Every reliable packet is kept in a waiting table until its ACK arrives.
- Every **0.2 s** the sender checks the table. A packet whose ACK has not
  arrived within **1 s** of its last sending is sent again.
- A packet is sent at most **5 times** (first send + 4 retransmissions). After
  that it is removed from the table:
  - stream 0: the user sees `Delivery not confirmed: Peer P, seq=N`;
  - stream 1: it is dropped silently (the download logic in section 6.4
    recovers by asking another holder).
- Stream 0: when a peer is declared dead (section 5.3) or sends LEAVE, all
  CHAT messages waiting for an ACK from it are removed.

### 4.2 Receiver

- Sends an ACK for **every** reliable packet, including duplicates (the first
  ACK may have been lost). Each ACK names exactly one seq.
- Stream 0 (CHAT): delivery **in order and without duplicates** per sender
  (section 5.1).
- Stream 1 (file messages): **without duplicates**. The receiver remembers
  every `(sender port, header session, seq)` it has handled and ignores a
  packet it has seen before. File messages are handled in arrival order;
  ordering is not needed because every piece carries its own position
  (section 7).

### 4.3 Flow control on stream 1

There is no sliding window. Instead:

- The sender sends all pieces of **one chunk** (at most 64 packets) to a peer,
  then waits until every packet to that peer is acknowledged (at most 10 s)
  before it sends the next chunk.
- A holder serves **one chunk at a time per requesting peer**. Requests from
  different peers are served in parallel.

## 5. Membership and chat (stream 0)

### 5.1 CHAT payload and ordering

    {
      "version": 1,
      "type": "CHAT",
      "session": "<32 hex characters: the sender's full session id>",
      "seq": 7,
      "message": "hello everyone"
    }

- The `seq` in the JSON is equal to the `seq` in the header.
- A message is sent separately to every active peer (each with that peer's
  own next seq).
- The receiver accepts a CHAT only if `version` is 1, `session` is a non-empty
  string, `seq` is an integer >= 1 and `message` is a string.
- Ordering state is kept per `(sender port, session string)`, starting with
  `expected = 1`:
  - `seq < expected`: duplicate, ACKed and dropped;
  - `seq >= expected`: stored in a buffer;
  - then every buffered message with `seq == expected` is shown and
    `expected` grows by 1, until there is a gap.
- A restarted peer has a new session string, so its numbering starts at 1 again.

### 5.2 ACK payload on stream 0

    {
      "version": 1,
      "type": "ACK",
      "session": "<session id of the peer sending the ACK>",
      "ack_session": "<session id taken from the CHAT being acked>",
      "seq": 7
    }

The CHAT sender ignores an ACK whose `ack_session` is not its own session id
(it belongs to an earlier run of this peer).

### 5.3 Timers and peer states

| Event | Action |
|-------|--------|
| Every **2 s** | send HEARTBEAT to every active peer, and JOIN to every port 5001-5010 except its own (rediscovery) |
| JOIN, WELCOME, HEARTBEAT, CHAT or stream-0 ACK received from P | P is active, its "last seen" time = now |
| No such packet from P for more than **6 s** | P is declared crashed and removed (`Peer P inactive (timeout)`) |
| LEAVE received from P | P is removed at once (`Peer P left the group`) |

Stream-1 packets do not change "last seen". A peer that comes back answers the
next JOIN and becomes active again.

### 5.4 Join sequence (no server, no bootstrap peer)

    New peer N                          Every running peer M
        | ---- JOIN (to ports 5001-5010) ---> |
        |                                     | adds N to its active list
        | <--- WELCOME ---------------------- |
        | <--- FILE_ANNOUNCE (late) --------- |  one per known file, section 6.5
    adds M to its active list
        | <==== HEARTBEAT every 2 s ========> |

Every peer sends JOIN when it starts and again every 2 s, so peers that start
at different times still find each other.

### 5.5 Leave sequence

    Leaving peer L ---- LEAVE ----> every active peer   (each removes L)

LEAVE is sent once, without ACK, when the user types `/quit` (or the program
ends normally). If it is lost, the 6 s timeout removes L.

### 5.6 Crash

No message. Other peers detect it with the 6 s timeout.

### 5.7 Group chat sequence

    Sender S ---- CHAT {seq=n} ----> peer P
    Sender S <--- ACK  {seq=n} ----- peer P
    (no ACK after 1 s: S sends CHAT {seq=n} again, up to 5 sends in total)

## 6. File sharing (stream 1)

### 6.1 FileInfo (payload of FILE_ANNOUNCE)

    {
      "name": "video.mp4",
      "size": 2500000,
      "sha256": "<hex SHA-256 of the whole file>",
      "chunk_size": 65536,
      "chunks": ["<hex SHA-256 of chunk 0>", "<chunk 1>", "..."],
      "holders": [[5001, 5002], [5002, 5003], "..."],
      "late": true
    }

- Chunk `i` is bytes `i*65536` to `(i+1)*65536 - 1` of the file; the last
  chunk may be smaller.
- `holders[i]` is the list of ports that store chunk `i`.
- `late` is present (and `true`) only when the file is sent to a newly
  joined peer (section 6.5).
- A peer that already knows a file with the same `name` ignores the announce.

### 6.2 Placement rule

`members` = sorted list of all active ports **plus the sharer's own port** at
the moment of sharing, `n` = its length.

    holders[i] = [ members[i mod n], members[(i+1) mod n] ]

Every chunk is stored on 2 different peers. With `n >= 3` no peer stores
every chunk (each peer stores about `2/n` of the file).

### 6.3 Share sequence (`/share <file>`)

    Sharer S: split file into 64 KB chunks, compute SHA-256 of each chunk
              and of the file, compute holders with the placement rule
    S writes its own chunks (those with S in holders[i]) to its storage
    S ---- FILE_ANNOUNCE ----> every active peer
    S waits for all ACKs (at most 10 s)
    for each chunk i, for each holder H != S:
        S ---- STORE_CHUNK pieces ----> H
        S waits until H has acknowledged every piece (at most 10 s)
    H, when all pieces of chunk i have arrived:
        checks SHA-256 against FileInfo.chunks[i]
        correct: saves the chunk;  wrong: drops it

### 6.4 Download sequence (`/get <file>`, multi-source with fault tolerance)

    Downloader D: needed = chunks that D does not store itself
    for each needed chunk i:
        H = random alive holder of chunk i (not D)
        D ---- CHUNK_REQUEST {file, chunk: i} ----> H
    H has the chunk:     H ---- CHUNK_DATA pieces ----> D
    H lacks the chunk:   H ---- CHUNK_ERROR {file, chunk: i} ----> D
    D checks each chunk's SHA-256 when all its pieces have arrived

Because the holder of each chunk is chosen at random, the chunks come from
several peers **in parallel**.

Every **0.1 s** D checks each chunk that has not arrived. The holder asked for
chunk `i` has **failed** if any of these is true:

1. it sent CHUNK_ERROR for chunk `i`, or the chunk it sent had a wrong SHA-256;
2. it is no longer active (it sent LEAVE or reached the 6 s timeout);
3. no stream-1 packet came from it for **8 s** after the request.

Then D sends a new CHUNK_REQUEST for chunk `i` to a random other alive holder
in `holders[i]` (`Peer X is down, could not finish chunk i, asking peer Y
instead`). If there is no other alive holder and the old holder is only slow
(case 3), D asks the same holder again. Otherwise D keeps waiting.

When every chunk has arrived, D joins its own chunks and the received chunks
in order and checks the SHA-256 of the whole file. If it matches, the file is
saved; if not, or if chunks are still missing after **120 s**, the download fails.

### 6.5 New peer: file list and taking its share

    Running peer M, when it sees new peer N for the first time:
        M ---- FILE_ANNOUNCE {..., "late": true} ----> N   (one per known file)
    N, for each new file (first announce only):
        waits 3 s (to learn every member)
        members = sorted(active ports + N), n = len(members), k = index of N
        mine = every chunk i with  i mod n == k  that N does not store
        fetches "mine" exactly like a download (section 6.4)
        saves each chunk and adds N to holders[i]
        N ---- HAVE_CHUNK {file, chunk: i} ----> every active peer
    Peer receiving HAVE_CHUNK: adds the sender to holders[chunk]

The existing holders keep their copies, so a chunk taken by N now has 3 replicas.

### 6.6 Peer leaving or crashing

Holder lists are not changed when a peer leaves or crashes; a downloader
simply does not ask holders that are not active. Version 1 does not
re-replicate chunks: with 2 replicas per chunk, the loss of any one peer
never loses data.

## 7. Piece payload (CHUNK_DATA and STORE_CHUNK)

A chunk is sent as pieces of at most **1024 bytes** of file data. Each piece
is one packet with this JSON payload:

    {
      "file": "video.mp4",
      "chunk": 12,
      "piece": 0,
      "total_pieces": 64,
      "data": "<Base64 of up to 1024 bytes>"
    }

- `piece` = 0, 1, ..., `total_pieces - 1`; piece `p` holds bytes
  `p*1024` to `(p+1)*1024 - 1` of the chunk.
- The receiver collects pieces per `(file, chunk, message type)`. When it has
  `total_pieces` different pieces it joins them in order of `piece` and
  checks the chunk's SHA-256 against `FileInfo.chunks[chunk]`.
- A full piece packet is about 1460 bytes (14 B header + about 1450 B JSON
  with a short file name), so it fits in one 1500-byte Ethernet frame.

## 8. Local storage (not part of the wire format)

| What | Where |
|------|-------|
| Chunks a peer stores | `storage_<port>/<file name>.chunk<i>` |
| Files a peer downloaded | `downloads_<port>/<file name>` |

## 9. Constants summary

| Constant | Value |
|----------|-------|
| Protocol version | 1 |
| Header size | 14 bytes (`!BBBBIIH`) |
| Host / ports | 127.0.0.1 / 5001-5010 |
| Chunk size | 65536 bytes |
| Piece size | 1024 bytes of file data |
| ACK timeout | 1 s |
| Maximum sends of one packet | 5 |
| Retransmission check period | 0.2 s |
| Heartbeat and rediscovery interval | 2 s |
| Crash timeout | 6 s |
| Silent-holder timeout during download | 8 s |
| Wait for ACKs before next chunk | at most 10 s |
| Download timeout | 120 s |
| New-peer wait before taking its share | 3 s |
| Replication factor | 2 (3 for chunks taken by a new peer) |
| Hash | SHA-256, per chunk and per file |
