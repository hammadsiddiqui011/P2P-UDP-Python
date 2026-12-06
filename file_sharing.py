"""File sharing part of the peer (uses stream 1 of our protocol).

Step 5: /share a file -> cut it into chunks, choose 2 peers for every chunk,
        and announce the file to every peer. /files shows the shared files.

File packets use their own sequence numbers and their own ACK table,
so they never mix with the chat messages of peer.py (stream 0).
"""

import base64
import hashlib
import os
import random
import threading
import time

import protocol

CHUNK_SIZE = 64 * 1024    # 64 KB per chunk
ACK_TIMEOUT = 0.3         # seconds before sending a packet again (LAN round trip is ~1 ms)
MAX_ATTEMPTS = 10
FILE_STREAM = 1

my_id = ""            # "ip:port" of this peer
my_port = 0           # used for the folder names
session_number = 0
loss_rate = 0.0       # only written to the results file
lock = threading.Lock()

files = {}            # file name -> information about the file
next_seq = {}         # peer id -> last seq number used on stream 1
waiting_ack = {}      # (peer id, seq) -> packet waiting for its ACK
already_seen = set()  # (peer id, session, seq) of packets already handled
last_heard = {}       # peer id -> time we last got a file packet from it
bad_chunks = set()    # (file, chunk, peer id): that peer could not give us that chunk
STUCK_TIMEOUT = 8     # seconds without any packet from a holder before we give up on it
active_peers = {}     # same dictionary as in peer.py (peers that are alive)


def setup(peer_id, session, peers, loss=0.0):
    """Called once by peer.py when the peer starts."""

    global my_id, my_port, session_number, active_peers, loss_rate

    my_id = peer_id
    my_port = protocol.to_address(peer_id)[1]
    session_number = session
    active_peers = peers      # peer.py keeps this up to date (join, leave, crash)
    loss_rate = loss

    os.makedirs(storage_folder(), exist_ok=True)


def storage_folder():
    """Folder where this peer keeps its chunks, e.g. storage_5001."""

    return f"storage_{my_port}"


def calculate_hash(data):
    """SHA-256 fingerprint of some bytes."""

    return hashlib.sha256(data).hexdigest()


# ---------------- reliable sending on stream 1 ----------------

def send_reliable(sock, peer, msg_type, data):
    """Send a file packet and remember it until its ACK arrives."""

    with lock:
        seq = next_seq.get(peer, 0) + 1
        next_seq[peer] = seq

        packet = protocol.make_packet(
            msg_type, session_number, seq, data,
            reliable=True, stream=FILE_STREAM
        )

        waiting_ack[(peer, seq)] = {
            "packet": packet,
            "last_sent": time.monotonic(),
            "attempts": 1
        }

    sock.sendto(packet, protocol.to_address(peer))


def resend_missing(sock):
    """Send again every file packet whose ACK did not come back in time.

    peer.py calls this every 0.2 seconds.
    """

    now = time.monotonic()
    to_resend = []

    with lock:
        for key, record in list(waiting_ack.items()):

            if now - record["last_sent"] < ACK_TIMEOUT:
                continue

            if record["attempts"] >= MAX_ATTEMPTS:
                del waiting_ack[key]      # give up on this packet
                continue

            record["attempts"] += 1
            record["last_sent"] = now
            to_resend.append((key[0], record["packet"]))

    for peer, packet in to_resend:
        try:
            sock.sendto(packet, protocol.to_address(peer))
        except OSError:
            pass


# ---------------- receiving on stream 1 ----------------

def handle_packet(sock, sender, packet):
    """peer.py gives every stream-1 packet to this function."""

    # Any file packet from this peer shows that it is still alive
    last_heard[sender] = time.monotonic()

    # An ACK: the other peer got our packet, stop waiting for it
    if packet["type"] == protocol.ACK:
        with lock:
            waiting_ack.pop((sender, packet["seq"]), None)
        return

    # Always send an ACK, even for a duplicate (our first ACK may have been lost)
    ack = protocol.make_packet(
        protocol.ACK, session_number, packet["seq"], stream=FILE_STREAM
    )
    sock.sendto(ack, protocol.to_address(sender))

    # Ignore a packet we already handled (a duplicate)
    key = (sender, packet["session"], packet["seq"])

    with lock:
        if key in already_seen:
            return
        already_seen.add(key)

    data = packet["data"]

    if packet["type"] == protocol.FILE_ANNOUNCE:

        with lock:
            if data["name"] in files:
                return                  # we already know this file
            files[data["name"]] = data

        print(
            f"\nNew shared file: {data['name']} "
            f"({data['size']} bytes, {len(data['chunks'])} chunks)"
        )
        print("You: ", end="", flush=True)

        # Step 9: I joined after this file was shared, so I take my share of it
        if data.get("late"):
            threading.Thread(target=take_share, args=(sock, data["name"])).start()

    if packet["type"] == protocol.HAVE_CHUNK:
        # Another peer now stores this chunk: add it to the holders
        with lock:
            info = files.get(data["file"])
            if info is not None:
                holders = info["holders"][data["chunk"]]
                if sender not in holders:
                    holders.append(sender)

    if packet["type"] == protocol.STORE_CHUNK:
        receive_piece(data)

    if packet["type"] == protocol.CHUNK_DATA:
        receive_piece(data, protocol.CHUNK_DATA, sender)

    if packet["type"] == protocol.CHUNK_ERROR:
        # The peer does not have the chunk we asked for
        with lock:
            bad_chunks.add((data["file"], data["chunk"], sender))

    if packet["type"] == protocol.CHUNK_REQUEST:
        # send it from a new thread, so this peer can keep receiving
        threading.Thread(target=serve_chunk,
                         args=(sock, sender, data["file"], data["chunk"])).start()


# ---------------- commands ----------------

def share_file(sock, path, peer_ids):
    """/share <path>: cut the file into chunks and announce it."""

    if not os.path.isfile(path):
        print("File not found:", path)
        return

    with open(path, "rb") as f:
        file_data = f.read()

    name = os.path.basename(path)

    # 1. Cut the file into chunks
    chunks = []
    for start in range(0, len(file_data), CHUNK_SIZE):
        chunks.append(file_data[start:start + CHUNK_SIZE])

    # 2. Placement rule: chunk i -> peer (i mod n) and peer ((i+1) mod n)
    all_peers = sorted(peer_ids + [my_id])
    n = len(all_peers)

    holders = []
    for i in range(len(chunks)):
        first = all_peers[i % n]
        second = all_peers[(i + 1) % n]
        holders.append([first, second])

    # 3. Information about the file (like Umar's manifest.json)
    info = {
        "name": name,
        "size": len(file_data),
        "sha256": calculate_hash(file_data),
        "chunk_size": CHUNK_SIZE,
        "chunks": [calculate_hash(chunk) for chunk in chunks],
        "holders": holders
    }

    with lock:
        files[name] = info

    # 4. Keep the chunks that the rule gives to me
    for i in range(len(chunks)):
        if my_id in holders[i]:
            chunk_path = os.path.join(storage_folder(), f"{name}.chunk{i}")
            with open(chunk_path, "wb") as f:
                f.write(chunks[i])

    # 5. Tell every peer about the file
    for peer in peer_ids:
        send_reliable(sock, peer, protocol.FILE_ANNOUNCE, info)

    # 6. Send every chunk to its holders (each chunk goes to 2 peers)
    wait_for_acks()          # first make sure everyone got the announcement

    sent = 0
    for i in range(len(chunks)):
        for peer in holders[i]:
            if peer != my_id:
                send_chunk(sock, peer, name, i, chunks[i])
                sent += 1

    print(f"Shared {name}: {len(chunks)} chunks, announced to {len(peer_ids)} peer(s), "
          f"sent {sent} chunk copies.")


def show_files():
    """/files: list shared files and how many chunks each peer should store."""

    with lock:
        if not files:
            print("No shared files yet.")
            return

        for name, info in files.items():
            print(f"{name}: {info['size']} bytes, {len(info['chunks'])} chunks")

            count = {}
            for pair in info["holders"]:
                for peer in pair:
                    count[peer] = count.get(peer, 0) + 1

            for peer in sorted(count):
                print(f"   peer {peer} stores {count[peer]} chunks")


# ---------------- step 6: sending and storing chunks ----------------

PIECE_SIZE = 1024     # bytes of file data in one packet
incoming = {}         # (file name, chunk number) -> {piece number: bytes}


def wait_for_acks(peer=None, timeout=10):
    """Wait until our packets (to one peer, or to everyone) are acknowledged."""

    deadline = time.monotonic() + timeout

    while time.monotonic() < deadline:

        with lock:
            still_waiting = 0
            for key in waiting_ack:
                if peer is None or key[0] == peer:
                    still_waiting += 1

        if still_waiting == 0:
            return

        time.sleep(0.01)


def send_chunk(sock, peer, name, index, chunk, msg_type=protocol.STORE_CHUNK):
    """Send one chunk to a peer as 1 KB pieces (STORE_CHUNK messages)."""

    # Cut the chunk into small pieces that fit in one UDP packet
    pieces = []
    for start in range(0, len(chunk), PIECE_SIZE):
        pieces.append(chunk[start:start + PIECE_SIZE])

    for number in range(len(pieces)):
        data = {
            "file": name,
            "chunk": index,
            "piece": number,
            "total_pieces": len(pieces),
            "data": base64.b64encode(pieces[number]).decode("ascii")
        }
        send_reliable(sock, peer, msg_type, data)

    # Wait until this chunk has arrived before sending the next one,
    # so we do not flood the other peer with thousands of packets at once
    wait_for_acks(peer)


def receive_piece(data, msg_type=protocol.STORE_CHUNK, sender=None):
    """Collect the pieces of a chunk. When it is complete, check it and save it."""

    name = data["file"]
    index = data["chunk"]
    key = (name, index, msg_type)

    with lock:
        if key not in incoming:
            incoming[key] = {}

        incoming[key][data["piece"]] = base64.b64decode(data["data"])

        # Not all pieces yet: wait for more
        if len(incoming[key]) < data["total_pieces"]:
            return

        pieces = incoming.pop(key)
        info = files.get(name)

    # Join the pieces in the right order
    chunk = b""
    for number in range(data["total_pieces"]):
        chunk = chunk + pieces[number]

    # Check the fingerprint before saving
    if info is None or calculate_hash(chunk) != info["chunks"][index]:
        if msg_type == protocol.CHUNK_DATA:
            with lock:
                bad_chunks.add((name, index, sender))   # ask the other holder
        print(f"\nChunk {index} of {name} is damaged, not saved.")
        print("You: ", end="", flush=True)
        return

    if msg_type == protocol.CHUNK_DATA:
        downloaded[(name, index)] = chunk
        return

    chunk_path = os.path.join(storage_folder(), f"{name}.chunk{index}")
    with open(chunk_path, "wb") as f:
        f.write(chunk)

    # When all my chunks of this file are stored, tell the user
    my_total = 0
    for pair in info["holders"]:
        if my_id in pair:
            my_total += 1

    stored = 0
    for file_name in os.listdir(storage_folder()):
        if file_name.startswith(f"{name}.chunk"):
            stored += 1

    if stored == my_total:
        print(f"\nStored all {stored} of my chunks of {name} (SHA-256 checked).")
        print("You: ", end="", flush=True)


# ---------------- step 7: downloading a file ----------------

downloaded = {}     # (file name, chunk number) -> chunk received from another peer


serving = {}        # peer id -> lock, so I send that peer one chunk at a time


def serve_chunk(sock, peer, name, index):
    """Another peer asked me for a chunk: send it, or say I do not have it."""

    with lock:
        if peer not in serving:
            serving[peer] = threading.Lock()
        peer_lock = serving[peer]

    with peer_lock:
        send_one_chunk(sock, peer, name, index)


def send_one_chunk(sock, peer, name, index):
    chunk_path = os.path.join(storage_folder(), f"{name}.chunk{index}")

    if os.path.isfile(chunk_path):
        with open(chunk_path, "rb") as f:
            chunk = f.read()
        send_chunk(sock, peer, name, index, chunk, protocol.CHUNK_DATA)
    else:
        send_reliable(sock, peer, protocol.CHUNK_ERROR, {"file": name, "chunk": index})


# ---------------- step 8: fault tolerance during a download ----------------

def fetch_chunks(sock, name, info, needed, timeout=120):
    """Ask holders for the chunks in 'needed' and wait for them.

    If a holder crashes, leaves, says CHUNK_ERROR or sends a damaged chunk,
    the same chunk is asked again from another holder of that chunk.
    Returns (chunks that did not arrive, {peer: chunks asked}, switches).
    """

    asked = {}          # peer -> how many chunks I asked it for
    current = {}        # chunk number -> (peer I asked, time I asked)
    switches = 0
    start_time = time.monotonic()

    def ask(i, peer):
        with lock:
            bad_chunks.discard((name, i, peer))
        current[i] = (peer, time.monotonic())
        asked[peer] = asked.get(peer, 0) + 1
        send_reliable(sock, peer, protocol.CHUNK_REQUEST, {"file": name, "chunk": i})

    # 1. Ask for every chunk, from one of its holders (chosen at random)
    for i in needed:
        options = [p for p in info["holders"][i] if p != my_id]
        alive = [p for p in options if p in active_peers]
        ask(i, random.choice(alive or options))

    # 2. Wait for the chunks. Switch to another holder when one fails.
    while True:
        waiting = [i for i in needed if (name, i) not in downloaded]

        if not waiting:
            return [], asked, switches

        if time.monotonic() - start_time > timeout:
            return waiting, asked, switches

        now = time.monotonic()

        for i in waiting:
            peer, asked_at = current[i]

            with lock:
                said_no = (name, i, peer) in bad_chunks
            gone = peer not in active_peers          # peer left or crashed
            heard = last_heard.get(peer, 0)
            stuck = now - max(asked_at, heard) > STUCK_TIMEOUT

            if not said_no and not gone and not stuck:
                continue

            # Other holders of this chunk that are still alive
            others = []
            for p in info["holders"][i]:
                if p != my_id and p != peer and p in active_peers:
                    others.append(p)

            if others:
                new_peer = random.choice(others)
            elif stuck and not gone:
                new_peer = peer          # no other copy alive: ask the same peer again
            else:
                continue                 # no holder can give this chunk now, keep waiting

            if said_no:
                reason = "could not give"
            elif gone:
                reason = "is down, could not finish"
            else:
                reason = "is not sending"
            if new_peer == peer:
                print(f"\nPeer {peer} {reason} chunk {i}, asking it again.")
            else:
                print(f"\nPeer {peer} {reason} chunk {i}, asking peer {new_peer} instead.")
            print("You: ", end="", flush=True)

            switches += 1
            ask(i, new_peer)

        time.sleep(0.1)


def download_file(sock, name):
    """/get <file>: collect all chunks and rebuild the file."""

    with lock:
        info = files.get(name)

    if info is None:
        print("Unknown file:", name)
        return

    total = len(info["chunks"])
    start_time = time.monotonic()

    needed = []
    for i in range(total):
        my_copy = os.path.join(storage_folder(), f"{name}.chunk{i}")
        if not os.path.isfile(my_copy):
            needed.append(i)

    missing, asked, switches = fetch_chunks(sock, name, info, needed)

    if missing:
        print(f"\nDownload failed: chunks {missing} did not arrive.")
        print("You: ", end="", flush=True)
        return

    # 3. Put the file together: my own chunks + the chunks that arrived
    file_data = b""

    for i in range(total):
        my_copy = os.path.join(storage_folder(), f"{name}.chunk{i}")

        if os.path.isfile(my_copy):
            with open(my_copy, "rb") as f:
                file_data = file_data + f.read()
        else:
            file_data = file_data + downloaded.pop((name, i))

    # 4. Check the fingerprint of the whole file, then save it
    if calculate_hash(file_data) != info["sha256"]:
        print("\nDownload failed: the file is damaged.")
        print("You: ", end="", flush=True)
        return

    os.makedirs(f"downloads_{my_port}", exist_ok=True)
    with open(f"downloads_{my_port}/{name}", "wb") as f:
        f.write(file_data)

    seconds = time.monotonic() - start_time
    print(f"\nDownloaded {name} in {seconds:.1f} s, SHA-256 OK.")
    print(f"Chunks asked from peers: {asked}, holder switches: {switches}")
    save_result(name, info["size"], seconds, asked, switches)
    print("You: ", end="", flush=True)


# ---------------- step 9: a new peer gets the file list and takes its share ----------------

taking_share = set()    # files I am already fetching my share of


def welcome_new_peer(sock, peer):
    """peer.py calls this when a peer joins: send it every file we know."""

    with lock:
        known = [dict(info) for info in files.values()]

    for info in known:
        info["late"] = True         # tells the new peer to take its share
        send_reliable(sock, peer, protocol.FILE_ANNOUNCE, info)


def take_share(sock, name):
    """I joined late: fetch the chunks the placement rule gives me, store them,
    and tell every peer with HAVE_CHUNK."""

    with lock:
        if name in taking_share:
            return
        taking_share.add(name)

    time.sleep(3)       # wait a moment so I know every peer in the group

    with lock:
        info = files[name]

    members = sorted(list(active_peers.keys()) + [my_id])
    n = len(members)
    k = members.index(my_id)

    # Rule from PROTOCOL.md: new peer at position k takes every chunk i with i mod n == k
    mine = []
    for i in range(len(info["chunks"])):
        chunk_path = os.path.join(storage_folder(), f"{name}.chunk{i}")
        if i % n == k and not os.path.isfile(chunk_path):
            mine.append(i)

    print(f"\nI am peer {k + 1} of {n}: fetching my share of {name} ({len(mine)} chunks).")
    print("You: ", end="", flush=True)

    missing, asked, switches = fetch_chunks(sock, name, info, mine)

    stored = 0
    for i in mine:
        chunk = downloaded.pop((name, i), None)
        if chunk is None:
            continue

        chunk_path = os.path.join(storage_folder(), f"{name}.chunk{i}")
        with open(chunk_path, "wb") as f:
            f.write(chunk)
        stored += 1

        with lock:
            if my_id not in info["holders"][i]:
                info["holders"][i].append(my_id)

        # Tell every peer that I now hold this chunk
        for peer in list(active_peers.keys()):
            send_reliable(sock, peer, protocol.HAVE_CHUNK, {"file": name, "chunk": i})

    print(f"\nTook my share of {name}: stored {stored} chunks (SHA-256 checked), "
          f"sent HAVE_CHUNK to {len(active_peers)} peer(s). Asked: {asked}")
    if missing:
        print(f"Could not get chunks {missing}.")
    print("You: ", end="", flush=True)


# ---------------- measurements for the report ----------------

def save_result(name, size, seconds, asked, switches):
    """Add one line per finished download to results_<port>.csv."""

    path = f"results_{my_port}.csv"
    new_file = not os.path.isfile(path)

    with open(path, "a") as f:
        if new_file:
            f.write("time,file,size_bytes,seconds,mbit_per_s,sources,switches,loss\n")
        mbit = size * 8 / seconds / 1_000_000 if seconds > 0 else 0
        f.write(f"{time.strftime('%H:%M:%S')},{name},{size},{seconds:.2f},"
                f"{mbit:.2f},{len(asked)},{switches},{loss_rate}\n")
