#include "UdpSocket.h"

#include <vector>

#include "SocketApi.h"

namespace p2p {

// ---------------- NetworkSession ----------------

NetworkSession::NetworkSession() {
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) throw NetworkError("WSAStartup failed");
#endif
}

NetworkSession::~NetworkSession() {
#ifdef _WIN32
    WSACleanup();
#endif
}

// ---------------- UdpSocket ----------------

UdpSocket::UdpSocket() {
    net::NativeSocket s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == net::kInvalidSocket) throw NetworkError("cannot create UDP socket");
    handle_ = static_cast<Handle>(s);
    open_ = true;
}

UdpSocket::~UdpSocket() {
    close();
}

void UdpSocket::enableBroadcast() {
    int on = 1;
    setsockopt(static_cast<net::NativeSocket>(handle_), SOL_SOCKET, SO_BROADCAST,
               reinterpret_cast<const char*>(&on), sizeof(on));
}

void UdpSocket::bind(const std::string& ip, uint16_t port) {
    sockaddr_in local = net::toSockaddr(Address{ip, port});
    if (::bind(static_cast<net::NativeSocket>(handle_), reinterpret_cast<sockaddr*>(&local), sizeof(local)) != 0) {
        throw NetworkError("cannot bind " + ip + ":" + std::to_string(port) + " (error " +
                           std::to_string(net::lastError()) + ", is the port already in use?)");
    }
}

void UdpSocket::setReceiveTimeout(double seconds) {
#ifdef _WIN32
    DWORD milliseconds = static_cast<DWORD>(seconds * 1000);
    setsockopt(static_cast<net::NativeSocket>(handle_), SOL_SOCKET, SO_RCVTIMEO,
               reinterpret_cast<const char*>(&milliseconds), sizeof(milliseconds));
#else
    timeval value{};
    value.tv_sec = static_cast<long>(seconds);
    value.tv_usec = static_cast<long>((seconds - static_cast<double>(value.tv_sec)) * 1000000);
    setsockopt(handle_, SOL_SOCKET, SO_RCVTIMEO, &value, sizeof(value));
#endif
}

void UdpSocket::sendTo(const std::string& bytes, const Address& to) {
    if (!open_) throw NetworkError("socket is closed");

    sockaddr_in target = net::toSockaddr(to);
    auto sent = sendto(static_cast<net::NativeSocket>(handle_), bytes.data(), static_cast<int>(bytes.size()), 0,
                       reinterpret_cast<sockaddr*>(&target), sizeof(target));
    if (sent < 0) {
        throw NetworkError("send to " + to.toId() + " failed (error " + std::to_string(net::lastError()) + ")");
    }
}

UdpSocket::Result UdpSocket::receiveFrom(std::string& bytes, Address& from, size_t maxSize) {
    if (!open_) return Result::Closed;

    std::vector<char> buffer(maxSize);
    sockaddr_in sender{};
    net::SocketLength length = sizeof(sender);

    auto received = recvfrom(static_cast<net::NativeSocket>(handle_), buffer.data(), static_cast<int>(buffer.size()),
                             0, reinterpret_cast<sockaddr*>(&sender), &length);
    if (received < 0) {
        int error = net::lastError();
#ifdef _WIN32
        if (error == WSAETIMEDOUT) return Result::Timeout;
        // Windows only: a packet we sent to a port with no peer on it (for
        // example a JOIN to 5005) comes back as this error. Ignore it.
        if (error == WSAECONNRESET) return Result::Reset;
#else
        if (error == EAGAIN || error == EWOULDBLOCK || error == EINTR) return Result::Timeout;
        if (error == ECONNREFUSED) return Result::Reset;
#endif
        return Result::Closed;
    }

    bytes.assign(buffer.data(), static_cast<size_t>(received));
    from = net::fromSockaddr(sender);
    return Result::Received;
}

void UdpSocket::close() {
    if (!open_) return;
    open_ = false;
#ifndef _WIN32
    ::shutdown(handle_, SHUT_RDWR);   // wakes up a thread blocked in recvfrom()
#endif
    net::closeNative(static_cast<net::NativeSocket>(handle_));
}

}  // namespace p2p
