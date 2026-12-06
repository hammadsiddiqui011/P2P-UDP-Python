// Who this peer is: its peer id and its session for this run.

#pragma once

#include <cstdint>
#include <string>

#include "../common/Random.h"

namespace p2p {

struct Identity {
    std::string myId;            // "ip:port" of this peer, e.g. "192.168.1.5:5001"
    uint16_t myPort = 0;         // used for the folder names
    std::string sessionId;       // 32 random hex characters, new on every start
    uint32_t sessionNumber = 0;  // the session field of our header

    static Identity create(const std::string& ip, uint16_t port) {
        Identity identity;
        identity.myId = ip + ":" + std::to_string(port);
        identity.myPort = port;
        identity.sessionId = Random::hex(32);
        // The header needs the session as a number: use its first 8 hex digits
        identity.sessionNumber = static_cast<uint32_t>(std::stoul(identity.sessionId.substr(0, 8), nullptr, 16));
        return identity;
    }
};

}  // namespace p2p
