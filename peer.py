import argparse
import random
import socket
import threading
import time
import uuid

import protocol
import file_sharing

FIRST_PORT = 5001
LAST_PORT = 5010

VERSION = 1
HEARTBEAT_INTERVAL = 2
FAILURE_TIMEOUT = 6
ACK_TIMEOUT = 1
MAX_ATTEMPTS = 10

SESSION_ID = uuid.uuid4().hex
SESSION_NUMBER = int(SESSION_ID[:8], 16)   # the session field of our header

my_id = ""            # "ip:port" of this peer, e.g. "192.168.1.5:5001"
join_ids = []         # peers given with --join (bootstrap peers, optional)
broadcast_ips = []    # addresses JOIN is broadcast to
loss_rate = 0.0       # --loss: drop this part of received packets (for tests)
peer_sessions = {}    # header session number -> peer id


def find_my_ip():
    """IP address of the network card that leads to the LAN.

    connect() on a UDP socket sends nothing, it only picks the interface.
    """

    test_socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    try:
        test_socket.connect(("8.8.8.8", 80))
        return test_socket.getsockname()[0]
    except OSError:
        return "127.0.0.1"
    finally:
        test_socket.close()


def send_to(sock, peer_id, packet_bytes):
    sock.sendto(packet_bytes, protocol.to_address(peer_id))


def make_packet(msg_type, data=None, seq=0, reliable=False):
    """Stream 0 packet with our session number in the header."""

    return protocol.make_packet(msg_type, SESSION_NUMBER, seq, data, reliable)


def discover_peers(sock):
    """Broadcast JOIN to every peer port on the LAN, and to the --join peers."""

    join = make_packet(protocol.JOIN)

    for ip in broadcast_ips:
        for port in range(FIRST_PORT, LAST_PORT + 1):
            try:
                sock.sendto(join, (ip, port))
            except OSError:
                pass

    for peer_id in join_ids:
        try:
            send_to(sock, peer_id, join)
        except OSError:
            pass


def receive_messages(
    sock, active_peers,
    pending, receive_state, lock, stop_event
):
    """Receive peer messages and acknowledgments."""

    while not stop_event.is_set():

        try:
            data, address = sock.recvfrom(65535)

            if not FIRST_PORT <= address[1] <= LAST_PORT:
                continue

            # --loss: pretend the network lost this packet
            if loss_rate and random.random() < loss_rate:
                continue

            packet = protocol.read_packet(data)

            if packet is None:
                continue

            # Our own broadcast JOIN comes back to us: ignore it
            if packet["session"] == SESSION_NUMBER:
                continue

            sender = protocol.make_id(address)

            # File-sharing packets (stream 1) go to file_sharing.py
            if packet["stream"] == 1:
                file_sharing.handle_packet(sock, sender, packet)
                continue

            msg_type = packet["type"]
            message = packet["data"]

            # A peer is leaving the group on purpose
            if msg_type == protocol.LEAVE:

                with lock:
                    if sender in active_peers:
                        del active_peers[sender]

                    # Stop waiting for ACKs from the peer that left
                    for key in list(pending.keys()):
                        if key[0] == sender:
                            del pending[key]

                print(f"\nPeer {sender} left the group.")
                print("You: ", end="", flush=True)
                continue

            # Handle discovery and heartbeat
            if msg_type in (protocol.JOIN, protocol.WELCOME, protocol.HEARTBEAT):

                with lock:
                    # A laptop with several network cards (VirtualBox, VPN...)
                    # can send the same broadcast from two IPs: keep one id per peer
                    first_id = peer_sessions.get(packet["session"])
                    if first_id and first_id != sender and first_id in active_peers:
                        continue
                    peer_sessions[packet["session"]] = sender

                    is_new = sender not in active_peers
                    active_peers[sender] = time.monotonic()
                    others = [p for p in active_peers if p != sender]

                if is_new:
                    print(f"\nPeer {sender} is now active.")
                    print("You: ", end="", flush=True)

                    # Give the new peer the list of shared files
                    file_sharing.welcome_new_peer(sock, sender)

                if msg_type == protocol.JOIN:
                    # Tell the new peer who else is in the group
                    send_to(sock, sender,
                            make_packet(protocol.WELCOME, {"peers": others}))

                if msg_type == protocol.WELCOME:
                    # Say JOIN to every member we do not know yet
                    # (so the bootstrap peer is not needed after this)
                    for peer_id in message.get("peers", []):
                        with lock:
                            known = peer_id in active_peers
                        if not known and peer_id != my_id:
                            send_to(sock, peer_id, make_packet(protocol.JOIN))

                continue

            # CHAT and ACK messages are dictionaries
            if not isinstance(message, dict):
                continue

            if message.get("version") != VERSION:
                continue

            session = message.get("session")
            seq = message.get("seq")

            if not isinstance(session, str) or not session:
                continue

            if type(seq) is not int or seq < 1:
                continue

            # Handle ACK packets
            if msg_type == protocol.ACK:

                if message.get("ack_session") != SESSION_ID:
                    continue

                with lock:
                    active_peers[sender] = time.monotonic()

                    key = (sender, seq)

                    if key in pending:
                        del pending[key]

                        print(
                            f"\nACK received from Peer "
                            f"{sender} for seq={seq}"
                        )
                        print("You: ", end="", flush=True)

                continue

            if msg_type != protocol.CHAT:
                continue

            chat_text = message.get("message")

            if not isinstance(chat_text, str):
                continue

            # Prepare acknowledgment
            ack = {
                "version": VERSION,
                "type": "ACK",
                "session": SESSION_ID,
                "ack_session": session,
                "seq": seq
            }

            send_to(sock, sender, make_packet(protocol.ACK, ack, seq))

            # Maintain ordering per sender session
            key = (sender, session)
            delivered = []

            with lock:

                is_new = sender not in active_peers
                active_peers[sender] = time.monotonic()

                if key not in receive_state:
                    receive_state[key] = {
                        "expected": 1,
                        "buffer": {}
                    }

                state = receive_state[key]

                # Store messages not already delivered
                if seq >= state["expected"]:
                    state["buffer"][seq] = chat_text

                # Deliver only consecutive messages
                while state["expected"] in state["buffer"]:

                    current = state["expected"]
                    text = state["buffer"].pop(current)

                    delivered.append((current, text))
                    state["expected"] += 1

            if is_new:
                print(f"\nPeer {sender} is now active.")

            for number, text in delivered:

                print(
                    f"\n[Peer {sender}, "
                    f"seq={number}]: {text}"
                )

            if is_new or delivered:
                print("You: ", end="", flush=True)

        except socket.timeout:
            continue

        except (ValueError, UnicodeDecodeError, AttributeError, KeyError):
            continue

        except ConnectionResetError:
            # Windows only: a packet we sent to a port with no peer on it
            # (for example a JOIN to 5005) comes back as this error. Ignore it.
            continue

        except OSError:
            if not stop_event.is_set():
                print("\nReceive error.")
            break


def maintain_peers(
    sock, active_peers,
    pending, lock, stop_event
):
    """Send heartbeats and retry unacknowledged packets."""

    last_heartbeat = time.monotonic()

    while not stop_event.wait(0.2):

        now = time.monotonic()

        # Resend file packets that were not acknowledged
        file_sharing.resend_missing(sock)

        resend = []
        failed_messages = []
        failed_peers = []

        with lock:

            # Detect inactive peers
            for peer_id, last_seen in list(active_peers.items()):

                if now - last_seen > FAILURE_TIMEOUT:

                    del active_peers[peer_id]
                    failed_peers.append(peer_id)

            # Check messages waiting for ACK
            for key, record in list(pending.items()):

                peer_id, seq = key

                if peer_id in failed_peers:
                    del pending[key]
                    failed_messages.append(key)
                    continue

                if now - record["last_sent"] < ACK_TIMEOUT:
                    continue

                if record["attempts"] >= MAX_ATTEMPTS:
                    del pending[key]
                    failed_messages.append(key)
                    continue

                record["attempts"] += 1
                record["last_sent"] = now

                resend.append((
                    peer_id,
                    seq,
                    record["packet"],
                    record["attempts"]
                ))

            active_ids = list(active_peers.keys())

        # Report disconnected peers
        for peer_id in failed_peers:
            print(f"\nPeer {peer_id} inactive (timeout).")
            print("You: ", end="", flush=True)

        # Report unconfirmed deliveries
        for peer_id, seq in failed_messages:
            print(
                f"\nDelivery not confirmed: "
                f"Peer {peer_id}, seq={seq}"
            )
            print("You: ", end="", flush=True)

        # Retransmit missing packets
        for peer_id, seq, packet, attempt in resend:

            try:
                send_to(sock, peer_id, packet)

                print(
                    f"\nRetransmitting to Peer {peer_id}: "
                    f"seq={seq}, attempt={attempt}"
                )
                print("You: ", end="", flush=True)

            except OSError:
                pass

        # Regular heartbeat and rediscovery
        if now - last_heartbeat >= HEARTBEAT_INTERVAL:

            heartbeat = make_packet(protocol.HEARTBEAT)

            for peer_id in active_ids:
                try:
                    send_to(sock, peer_id, heartbeat)
                except OSError:
                    pass

            discover_peers(sock)
            last_heartbeat = now


def read_arguments():
    parser = argparse.ArgumentParser(description="P2P chat and file sharing over UDP")
    parser.add_argument("port", type=int, help="my port, 5001 to 5010")
    parser.add_argument("--ip", help="my LAN IP address (found automatically if not given)")
    parser.add_argument("--join", action="append", default=[],
                        help="ip:port of a running peer (only needed if broadcast is blocked)")
    parser.add_argument("--loss", type=float, default=0.0,
                        help="drop this part of received packets, e.g. 0.1 = 10%% (for tests)")
    parser.add_argument("--no-broadcast", action="store_true",
                        help="find peers only through --join (no LAN broadcast)")
    parser.add_argument("--local", action="store_true",
                        help="test on one computer only (127.0.0.1, no broadcast)")
    return parser.parse_args()


def main():

    global my_id, join_ids, broadcast_ips, loss_rate

    args = read_arguments()
    my_port = args.port

    if not FIRST_PORT <= my_port <= LAST_PORT:
        print("Port must be between 5001 and 5010.")
        return

    if args.local:
        my_ip = "127.0.0.1"
        broadcast_ips = ["127.0.0.1"]
    else:
        my_ip = args.ip or find_my_ip()
        # 255.255.255.255 = everyone on the LAN,
        # x.y.z.255 = everyone on our /24 subnet (some Windows PCs need this one)
        broadcast_ips = ["255.255.255.255", my_ip.rsplit(".", 1)[0] + ".255"]

    if args.no_broadcast:
        broadcast_ips = []

    my_id = f"{my_ip}:{my_port}"
    join_ids = args.join
    loss_rate = args.loss

    sock = socket.socket(
        socket.AF_INET,
        socket.SOCK_DGRAM
    )
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)

    active_peers = {}
    send_seq = {}
    pending = {}
    receive_state = {}

    lock = threading.Lock()
    stop_event = threading.Event()
    threads = []

    try:
        sock.bind(("127.0.0.1" if args.local else "0.0.0.0", my_port))
        sock.settimeout(0.2)

        file_sharing.setup(my_id, SESSION_NUMBER, active_peers, loss_rate)

        receiver_thread = threading.Thread(
            target=receive_messages,
            args=(
                sock, active_peers,
                pending, receive_state,
                lock, stop_event
            )
        )

        maintenance_thread = threading.Thread(
            target=maintain_peers,
            args=(
                sock, active_peers,
                pending, lock, stop_event
            )
        )

        threads = [
            receiver_thread,
            maintenance_thread
        ]

        receiver_thread.start()
        maintenance_thread.start()

        print(f"Reliable UDP Peer started: {my_id}")
        if loss_rate:
            print(f"Test mode: dropping {loss_rate * 100:.0f}% of received packets")
        print("Commands: /peers, /quit")
        print("File commands: /share <file>, /files, /get <file>")

        discover_peers(sock)

        while True:

            try:
                message = input("You: ")
            except (EOFError, KeyboardInterrupt):
                break

            if message.strip() == "/quit":
                break

            if message.strip().startswith("/share "):

                with lock:
                    peers_copy = list(active_peers.keys())

                file_sharing.share_file(sock, message.strip()[7:], peers_copy)
                continue

            if message.strip().startswith("/get "):
                name = message.strip()[5:]
                threading.Thread(target=file_sharing.download_file, args=(sock, name)).start()
                continue

            if message.strip() == "/files":
                file_sharing.show_files()
                continue

            if message.strip() == "/peers":

                with lock:
                    peers_copy = sorted(active_peers.keys())

                print("Active peers:", peers_copy)
                continue

            if not message:
                continue

            with lock:

                peers_copy = list(active_peers.keys())
                packets_to_send = []

                for peer_id in peers_copy:

                    seq = send_seq.get(peer_id, 0) + 1
                    send_seq[peer_id] = seq

                    chat = {
                        "version": VERSION,
                        "type": "CHAT",
                        "session": SESSION_ID,
                        "seq": seq,
                        "message": message
                    }
                    packet = make_packet(protocol.CHAT, chat, seq, reliable=True)

                    pending[(peer_id, seq)] = {
                        "packet": packet,
                        "last_sent": time.monotonic(),
                        "attempts": 1
                    }

                    packets_to_send.append(
                        (peer_id, packet)
                    )

            for peer_id, packet in packets_to_send:
                send_to(sock, peer_id, packet)

            print(
                f"Sent reliably to {len(peers_copy)} peer(s)."
            )

    except OSError as error:
        print(f"Network error: {error}")

    finally:

        # Tell everyone we are leaving (so they know it is not a crash)
        with lock:
            peers_copy = list(active_peers.keys())

        for peer_id in peers_copy:
            try:
                send_to(sock, peer_id, make_packet(protocol.LEAVE))
            except OSError:
                pass

        stop_event.set()

        for thread in threads:
            if thread.ident is not None:
                thread.join()

        sock.close()
        print("Peer closed.")


if __name__ == "__main__":
    main()
