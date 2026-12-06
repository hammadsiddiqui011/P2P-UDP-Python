// IPv4 address + port, and the peer id text "ip:port" used everywhere in the protocol.

#pragma once

#include <cstdint>
#include <string>

namespace p2p {

struct Address {
    std::string ip;
    uint16_t port = 0;

    bool operator==(const Address& other) const { return ip == other.ip && port == other.port; }
    bool operator!=(const Address& other) const { return !(*this == other); }

    // "ip:port", e.g. "192.168.1.5:5001"
    std::string toId() const { return ip + ":" + std::to_string(port); }

    // "ip:port" -> Address. Throws std::invalid_argument on bad text.
    static Address fromId(const std::string& peerId);

    // IP of the network card that leads to the LAN (default route).
    // connect() on a UDP socket sends nothing, it only picks the interface.
    // Returns "127.0.0.1" if there is no network.
    static std::string findMyIp();
};

}  // namespace p2p
