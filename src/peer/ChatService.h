// Group chat on stream 0: reliable (ACK + retransmission), in order and
// without duplicates for every sender (PROTOCOL.md section 5).

#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../net/UdpSocket.h"
#include "../protocol/Protocol.h"
#include "Identity.h"
#include "Membership.h"

namespace p2p {

class ChatService {
public:
    ChatService(UdpSocket& socket, Membership& membership, const Identity& identity);

    // Send a message to every active peer. Returns how many peers it went to.
    size_t send(const std::string& text);

    // A CHAT or stream-0 ACK arrived
    void handle(const std::string& sender, const Packet& packet);

    // The peer sent LEAVE: stop waiting for its ACKs
    void forgetPeer(const std::string& peerId);

    // Called every 0.2 s: give up on crashed peers, retransmit late packets
    void checkRetransmissions(const std::vector<std::string>& failedPeers);

private:
    struct Waiting {
        std::string packet;   // the bytes to send again
        double lastSent = 0;
        int attempts = 1;
    };

    struct ReceiveState {
        int64_t expected = 1;
        std::map<int64_t, std::string> buffer;   // seq -> text, waiting for its turn
    };

    void handleAck(const std::string& sender, const Json& message, int64_t seq);
    void handleChat(const std::string& sender, const Json& message, const std::string& session, int64_t seq);

    UdpSocket& socket_;
    Membership& membership_;
    const Identity& identity_;

    std::mutex lock_;
    std::map<std::string, uint32_t> sendSeq_;                              // peer -> last seq sent
    std::map<std::pair<std::string, int64_t>, Waiting> pending_;           // (peer, seq) -> waiting for ACK
    std::map<std::pair<std::string, std::string>, ReceiveState> receive_;  // (peer, session) -> ordering
};

}  // namespace p2p
