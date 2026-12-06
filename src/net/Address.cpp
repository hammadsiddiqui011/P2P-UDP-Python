#include "Address.h"

#include <stdexcept>

#include "SocketApi.h"

namespace p2p {

Address Address::fromId(const std::string& peerId) {
    size_t colon = peerId.rfind(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 == peerId.size()) {
        throw std::invalid_argument("bad peer id: " + peerId);
    }

    int port = std::stoi(peerId.substr(colon + 1));
    if (port < 0 || port > 65535) throw std::invalid_argument("bad port in peer id: " + peerId);

    return Address{peerId.substr(0, colon), static_cast<uint16_t>(port)};
}

std::string Address::findMyIp() {
    net::NativeSocket s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == net::kInvalidSocket) return "127.0.0.1";

    std::string ip = "127.0.0.1";
    try {
        sockaddr_in target = net::toSockaddr(Address{"8.8.8.8", 80});
        sockaddr_in mine{};
        net::SocketLength length = sizeof(mine);

        if (connect(s, reinterpret_cast<sockaddr*>(&target), sizeof(target)) == 0 &&
            getsockname(s, reinterpret_cast<sockaddr*>(&mine), &length) == 0) {
            ip = net::fromSockaddr(mine).ip;
        }
    } catch (const std::exception&) {
        // keep 127.0.0.1
    }

    net::closeNative(s);
    return ip;
}

}  // namespace p2p
