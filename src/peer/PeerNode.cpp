#include "PeerNode.h"

#include <cstdlib>
#include <iostream>

#include "../common/Clock.h"
#include "../common/Console.h"
#include "../common/Random.h"
#include "Settings.h"

namespace p2p {

PeerNode::PeerNode(const Config& config) : config_(config) {
    std::string myIp;

    if (config_.local) {
        myIp = "127.0.0.1";
        broadcastIps_ = {"127.0.0.1"};
    } else {
        myIp = config_.ip.empty() ? Address::findMyIp() : config_.ip;
        // 255.255.255.255 = everyone on the LAN,
        // x.y.z.255 = everyone on our /24 subnet (some Windows PCs need this one)
        broadcastIps_ = {"255.255.255.255", myIp.substr(0, myIp.rfind('.')) + ".255"};
    }

    if (config_.noBroadcast) broadcastIps_.clear();

    identity_ = Identity::create(myIp, config_.port);
}

PeerNode::~PeerNode() {
    stopping_ = true;
    if (receiver_.joinable()) receiver_.join();
    if (maintenance_.joinable()) maintenance_.join();
}

// ---------------- sending ----------------

std::string PeerNode::makePacket(MessageType type, const Json& data) {
    // Stream 0 packet with our session number in the header
    return PacketCodec::make(type, identity_.sessionNumber, 0, data);
}

void PeerNode::sendTo(const std::string& peerId, const std::string& packet) {
    try {
        socket_.sendTo(packet, Address::fromId(peerId));
    } catch (const std::exception&) {
        // a peer that cannot be reached is found by the heartbeat timeout
    }
}

void PeerNode::discoverPeers() {
    // Broadcast JOIN to every peer port on the LAN, and to the --join peers
    std::string join = makePacket(MessageType::Join);

    for (const std::string& ip : broadcastIps_) {
        for (uint16_t port = settings::FIRST_PORT; port <= settings::LAST_PORT; ++port) {
            try {
                socket_.sendTo(join, Address{ip, port});
            } catch (const std::exception&) {
            }
        }
    }

    for (const std::string& peerId : config_.joinIds) sendTo(peerId, join);
}

// ---------------- receiving ----------------

void PeerNode::receiveMessages() {
    std::string bytes;
    Address from;

    while (!stopping_) {
        UdpSocket::Result result = socket_.receiveFrom(bytes, from, settings::RECEIVE_BUFFER);

        if (result == UdpSocket::Result::Timeout || result == UdpSocket::Result::Reset) continue;
        if (result == UdpSocket::Result::Closed) {
            if (!stopping_) Console::event("Receive error.");
            break;
        }

        try {
            if (from.port < settings::FIRST_PORT || from.port > settings::LAST_PORT) continue;

            // --loss: pretend the network lost this packet
            if (config_.loss > 0 && Random::chance(config_.loss)) continue;

            std::optional<Packet> packet = PacketCodec::read(bytes);
            if (!packet) continue;

            // Our own broadcast JOIN comes back to us: ignore it
            if (packet->session == identity_.sessionNumber) continue;

            std::string sender = from.toId();

            // File-sharing packets (stream 1) go to FileSharing
            if (packet->stream == protocol::FILE_STREAM) {
                files_->handlePacket(sender, *packet);
                continue;
            }

            handleControl(sender, *packet);
        } catch (const std::exception&) {
            // a broken packet: ignore it
        }
    }
}

void PeerNode::handleControl(const std::string& sender, const Packet& packet) {
    switch (packet.type) {
        case MessageType::Leave: {
            // A peer is leaving the group on purpose
            membership_.remove(sender);
            chat_->forgetPeer(sender);   // stop waiting for ACKs from the peer that left
            Console::event("Peer " + sender + " left the group.");
            return;
        }

        case MessageType::Join:
        case MessageType::Welcome:
        case MessageType::Heartbeat: {
            bool isNew = false;
            std::vector<std::string> others;

            // A laptop with several network cards (VirtualBox, VPN...) can send the
            // same broadcast from two IPs: keep one id per peer
            if (!membership_.noteDiscovery(packet.session, sender, isNew, others)) return;

            if (isNew) {
                Console::event("Peer " + sender + " is now active.");
                files_->welcomeNewPeer(sender);   // give the new peer the list of shared files
            }

            if (packet.type == MessageType::Join) {
                // Tell the new peer who else is in the group
                Json peers = Json::array();
                for (const std::string& peerId : others) peers.push(peerId);
                Json data = Json::object();
                data["peers"] = peers;
                sendTo(sender, makePacket(MessageType::Welcome, data));
            }

            if (packet.type == MessageType::Welcome) {
                // Say JOIN to every member we do not know yet
                // (so the bootstrap peer is not needed after this)
                Json peers = packet.data.isObject() ? packet.data.get("peers") : Json();
                if (peers.isArray()) {
                    for (const Json& item : peers.asArray()) {
                        if (!item.isString()) continue;
                        const std::string& peerId = item.asString();
                        if (!membership_.isActive(peerId) && peerId != identity_.myId) {
                            sendTo(peerId, makePacket(MessageType::Join));
                        }
                    }
                }
            }
            return;
        }

        case MessageType::Ack:
        case MessageType::Chat:
            chat_->handle(sender, packet);
            return;

        default:
            return;
    }
}

// ---------------- timers ----------------

void PeerNode::maintainPeers() {
    // Send heartbeats and retry unacknowledged packets
    double lastHeartbeat = Clock::now();

    while (!stopping_) {
        Clock::sleep(settings::MAINTENANCE_PERIOD);
        if (stopping_) break;

        double now = Clock::now();

        // Resend file packets that were not acknowledged
        files_->resendMissing();

        // Detect inactive peers
        std::vector<std::string> failedPeers = membership_.expire(settings::FAILURE_TIMEOUT);
        for (const std::string& peerId : failedPeers) Console::event("Peer " + peerId + " inactive (timeout).");

        // Give up on crashed peers, retransmit chat messages without ACK
        chat_->checkRetransmissions(failedPeers);

        // Regular heartbeat and rediscovery
        if (now - lastHeartbeat >= settings::HEARTBEAT_INTERVAL) {
            std::string heartbeat = makePacket(MessageType::Heartbeat);
            for (const std::string& peerId : membership_.ids()) sendTo(peerId, heartbeat);

            discoverPeers();
            lastHeartbeat = now;
        }
    }
}

// ---------------- commands ----------------

void PeerNode::commandLoop() {
    std::string message;

    while (true) {
        Console::prompt();
        if (!std::getline(std::cin, message)) break;   // input ended (or Ctrl+C on Linux/macOS)

        if (!message.empty() && message.back() == '\r') message.pop_back();

        // the command without spaces at both ends
        size_t first = message.find_first_not_of(" \t");
        size_t last = message.find_last_not_of(" \t");
        std::string command = first == std::string::npos ? "" : message.substr(first, last - first + 1);

        if (command == "/quit") break;

        if (command.rfind("/share ", 0) == 0) {
            files_->shareFile(command.substr(7));
            continue;
        }

        if (command.rfind("/get ", 0) == 0) {
            files_->startDownload(command.substr(5));
            continue;
        }

        if (command == "/files") {
            files_->showFiles();
            continue;
        }

        if (command == "/peers") {
            std::string text = "Active peers: [";
            std::vector<std::string> peers = membership_.sortedIds();
            for (size_t i = 0; i < peers.size(); ++i) {
                if (i > 0) text += ", ";
                text += "'" + peers[i] + "'";
            }
            Console::line(text + "]");
            continue;
        }

        if (message.empty()) continue;

        size_t count = chat_->send(message);
        Console::line("Sent reliably to " + std::to_string(count) + " peer(s).");
    }
}

// ---------------- start and stop ----------------

int PeerNode::run() {
    int exitCode = 0;

    try {
        socket_.enableBroadcast();
        socket_.bind(config_.local ? "127.0.0.1" : "0.0.0.0", config_.port);
        socket_.setReceiveTimeout(settings::MAINTENANCE_PERIOD);

        chat_.reset(new ChatService(socket_, membership_, identity_));
        files_.reset(new FileSharing(socket_, membership_, identity_, config_.loss));

        receiver_ = std::thread(&PeerNode::receiveMessages, this);
        maintenance_ = std::thread(&PeerNode::maintainPeers, this);

        Console::line("Reliable UDP Peer started: " + identity_.myId);
        if (config_.loss > 0) {
            Console::line("Test mode: dropping " + std::to_string(static_cast<int>(config_.loss * 100 + 0.5)) +
                          "% of received packets");
        }
        Console::line("Commands: /peers, /quit");
        Console::line("File commands: /share <file>, /files, /get <file>");

        discoverPeers();
        commandLoop();
    } catch (const NetworkError& error) {
        Console::line(std::string("Network error: ") + error.what());
        exitCode = 1;
    }

    shutdown();
    return exitCode;
}

void PeerNode::leaveGroup() {
    // Tell everyone we are leaving (so they know it is not a crash)
    if (left_.exchange(true)) return;
    std::string leave = makePacket(MessageType::Leave);
    for (const std::string& peerId : membership_.ids()) sendTo(peerId, leave);
}

void PeerNode::shutdown() {
    leaveGroup();

    stopping_ = true;
    if (receiver_.joinable()) receiver_.join();
    if (maintenance_.joinable()) maintenance_.join();

    socket_.close();
    Console::line("Peer closed.");
}

}  // namespace p2p
