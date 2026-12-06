// One peer of the group: discovery, membership, heartbeats, chat and file
// sharing, all on one UDP socket.
//
// Threads:
//   receiver    - reads every packet and hands it to the right part
//   maintenance - every 0.2 s: retransmissions, crash detection,
//                 heartbeats and rediscovery every 2 s
//   main        - reads the user's commands

#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "../net/UdpSocket.h"
#include "ChatService.h"
#include "Config.h"
#include "FileSharing.h"
#include "Identity.h"
#include "Membership.h"

namespace p2p {

class PeerNode {
public:
    explicit PeerNode(const Config& config);
    ~PeerNode();

    // Runs until the user types /quit (or input ends). Returns the exit code.
    int run();

    // Ctrl+C: leave the group cleanly (sends LEAVE), like /quit
    void leaveGroup();

private:
    void receiveMessages();
    void maintainPeers();
    void discoverPeers();
    void handleControl(const std::string& sender, const Packet& packet);
    void sendTo(const std::string& peerId, const std::string& packet);
    std::string makePacket(MessageType type, const Json& data = Json());
    void commandLoop();
    void shutdown();

    Config config_;
    Identity identity_;
    std::vector<std::string> broadcastIps_;   // addresses JOIN is broadcast to

    UdpSocket socket_;
    Membership membership_;
    std::unique_ptr<ChatService> chat_;
    std::unique_ptr<FileSharing> files_;

    std::atomic<bool> stopping_{false};
    std::atomic<bool> left_{false};
    std::thread receiver_;
    std::thread maintenance_;
};

}  // namespace p2p
