// Platform socket headers and small helpers, used only inside src/net.

#pragma once

#include <string>

#include "Address.h"
#include "UdpSocket.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace p2p {
namespace net {

#ifdef _WIN32
using SocketLength = int;
using NativeSocket = SOCKET;
const NativeSocket kInvalidSocket = INVALID_SOCKET;
inline int lastError() { return WSAGetLastError(); }
inline void closeNative(NativeSocket s) { closesocket(s); }
#else
using SocketLength = socklen_t;
using NativeSocket = int;
const NativeSocket kInvalidSocket = -1;
inline int lastError() { return errno; }
inline void closeNative(NativeSocket s) { ::close(s); }
#endif

inline sockaddr_in toSockaddr(const Address& address) {
    sockaddr_in result{};
    result.sin_family = AF_INET;
    result.sin_port = htons(address.port);
    if (inet_pton(AF_INET, address.ip.c_str(), &result.sin_addr) != 1) {
        throw NetworkError("bad IPv4 address: " + address.ip);
    }
    return result;
}

inline Address fromSockaddr(const sockaddr_in& address) {
    char text[INET_ADDRSTRLEN] = {0};
    inet_ntop(AF_INET, &address.sin_addr, text, sizeof(text));
    return Address{text, ntohs(address.sin_port)};
}

}  // namespace net
}  // namespace p2p
