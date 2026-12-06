// UDP socket that works the same on Windows (Winsock) and Linux/macOS (BSD sockets).

#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

#include "Address.h"

namespace p2p {

class NetworkError : public std::runtime_error {
public:
    explicit NetworkError(const std::string& message) : std::runtime_error(message) {}
};

// Starts Winsock on Windows (does nothing elsewhere). Create one in main().
class NetworkSession {
public:
    NetworkSession();
    ~NetworkSession();
    NetworkSession(const NetworkSession&) = delete;
    NetworkSession& operator=(const NetworkSession&) = delete;
};

class UdpSocket {
public:
    enum class Result {
        Received,   // a datagram arrived
        Timeout,    // nothing arrived before the receive timeout
        Reset,      // Windows only: an earlier datagram hit a closed port (ignore it)
        Closed      // the socket was closed or failed
    };

    UdpSocket();
    ~UdpSocket();
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    void enableBroadcast();
    void bind(const std::string& ip, uint16_t port);   // "0.0.0.0" = all network cards
    void setReceiveTimeout(double seconds);

    // Safe to call from several threads at once. Throws NetworkError.
    void sendTo(const std::string& bytes, const Address& to);

    Result receiveFrom(std::string& bytes, Address& from, size_t maxSize = 65535);

    void close();

private:
#ifdef _WIN32
    using Handle = uintptr_t;
#else
    using Handle = int;
#endif
    Handle handle_;
    bool open_ = false;
};

}  // namespace p2p
