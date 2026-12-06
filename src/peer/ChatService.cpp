#include "ChatService.h"

#include <algorithm>
#include <tuple>

#include "../common/Clock.h"
#include "../common/Console.h"
#include "Settings.h"

namespace p2p {

ChatService::ChatService(UdpSocket& socket, Membership& membership, const Identity& identity)
    : socket_(socket), membership_(membership), identity_(identity) {}

size_t ChatService::send(const std::string& text) {
    std::vector<std::string> peers = membership_.ids();
    std::vector<std::pair<std::string, std::string>> packetsToSend;

    {
        std::lock_guard<std::mutex> guard(lock_);

        for (const std::string& peerId : peers) {
            uint32_t seq = ++sendSeq_[peerId];

            Json chat = Json::object();
            chat["version"] = int(protocol::VERSION);
            chat["type"] = "CHAT";
            chat["session"] = identity_.sessionId;
            chat["seq"] = seq;
            chat["message"] = text;

            std::string packet = PacketCodec::make(MessageType::Chat, identity_.sessionNumber, seq, chat, true);

            pending_[{peerId, seq}] = Waiting{packet, Clock::now(), 1};
            packetsToSend.emplace_back(peerId, packet);
        }
    }

    for (const auto& item : packetsToSend) {
        try {
            socket_.sendTo(item.second, Address::fromId(item.first));
        } catch (const std::exception&) {
            // the retransmission timer will try again
        }
    }

    return peers.size();
}

void ChatService::handle(const std::string& sender, const Packet& packet) {
    const Json& message = packet.data;

    // CHAT and ACK messages are dictionaries
    if (!message.isObject()) return;
    if (message.get("version") != Json(int(protocol::VERSION))) return;

    Json session = message.get("session");
    Json seq = message.get("seq");

    if (!session.isString() || session.asString().empty()) return;
    if (!seq.isInteger() || seq.asInt() < 1) return;

    if (packet.type == MessageType::Ack) {
        handleAck(sender, message, seq.asInt());
    } else if (packet.type == MessageType::Chat) {
        handleChat(sender, message, session.asString(), seq.asInt());
    }
}

void ChatService::handleAck(const std::string& sender, const Json& message, int64_t seq) {
    Json ackSession = message.get("ack_session");
    if (!ackSession.isString() || ackSession.asString() != identity_.sessionId) return;

    membership_.touch(sender);

    bool removed = false;
    {
        std::lock_guard<std::mutex> guard(lock_);
        removed = pending_.erase({sender, seq}) > 0;
    }

    if (removed) {
        Console::event("ACK received from Peer " + sender + " for seq=" + std::to_string(seq));
    }
}

void ChatService::handleChat(const std::string& sender, const Json& message, const std::string& session,
                             int64_t seq) {
    Json chatText = message.get("message");
    if (!chatText.isString()) return;

    // Acknowledge every CHAT, even a duplicate (our first ACK may have been lost)
    Json ack = Json::object();
    ack["version"] = int(protocol::VERSION);
    ack["type"] = "ACK";
    ack["session"] = identity_.sessionId;
    ack["ack_session"] = session;
    ack["seq"] = seq;

    try {
        socket_.sendTo(PacketCodec::make(MessageType::Ack, identity_.sessionNumber, static_cast<uint32_t>(seq), ack),
                       Address::fromId(sender));
    } catch (const std::exception&) {
        // the sender will retransmit and we will ACK again
    }

    // Maintain ordering per sender session
    std::vector<std::pair<int64_t, std::string>> delivered;
    bool isNew = membership_.touch(sender);

    {
        std::lock_guard<std::mutex> guard(lock_);
        ReceiveState& state = receive_[{sender, session}];

        // Store messages not already delivered
        if (seq >= state.expected) state.buffer[seq] = chatText.asString();

        // Deliver only consecutive messages
        while (true) {
            auto next = state.buffer.find(state.expected);
            if (next == state.buffer.end()) break;
            delivered.emplace_back(state.expected, next->second);
            state.buffer.erase(next);
            ++state.expected;
        }
    }

    if (!isNew && delivered.empty()) return;

    std::string text;
    if (isNew) text = "Peer " + sender + " is now active.";
    for (const auto& item : delivered) {
        if (!text.empty()) text += "\n\n";
        text += "[Peer " + sender + ", seq=" + std::to_string(item.first) + "]: " + item.second;
    }
    Console::event(text);
}

void ChatService::forgetPeer(const std::string& peerId) {
    std::lock_guard<std::mutex> guard(lock_);
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (it->first.first == peerId) it = pending_.erase(it);
        else ++it;
    }
}

void ChatService::checkRetransmissions(const std::vector<std::string>& failedPeers) {
    double now = Clock::now();

    std::vector<std::pair<std::string, int64_t>> failedMessages;
    std::vector<std::tuple<std::string, int64_t, std::string, int>> resend;

    {
        std::lock_guard<std::mutex> guard(lock_);

        for (auto it = pending_.begin(); it != pending_.end();) {
            const std::string& peerId = it->first.first;
            int64_t seq = it->first.second;
            Waiting& record = it->second;

            bool peerFailed = std::find(failedPeers.begin(), failedPeers.end(), peerId) != failedPeers.end();
            if (peerFailed) {
                failedMessages.push_back(it->first);
                it = pending_.erase(it);
                continue;
            }

            if (now - record.lastSent < settings::CHAT_ACK_TIMEOUT) {
                ++it;
                continue;
            }

            if (record.attempts >= settings::CHAT_MAX_ATTEMPTS) {
                failedMessages.push_back(it->first);
                it = pending_.erase(it);
                continue;
            }

            record.attempts += 1;
            record.lastSent = now;
            resend.emplace_back(peerId, seq, record.packet, record.attempts);
            ++it;
        }
    }

    // Report unconfirmed deliveries
    for (const auto& item : failedMessages) {
        Console::event("Delivery not confirmed: Peer " + item.first + ", seq=" + std::to_string(item.second));
    }

    // Retransmit missing packets
    for (const auto& item : resend) {
        try {
            socket_.sendTo(std::get<2>(item), Address::fromId(std::get<0>(item)));
            Console::event("Retransmitting to Peer " + std::get<0>(item) + ": seq=" +
                           std::to_string(std::get<1>(item)) + ", attempt=" + std::to_string(std::get<3>(item)));
        } catch (const std::exception&) {
            // try again on the next round
        }
    }
}

}  // namespace p2p
