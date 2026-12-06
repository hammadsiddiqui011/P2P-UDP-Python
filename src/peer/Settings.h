// All timers and sizes of the protocol in one place (see PROTOCOL.md section 9).

#pragma once

#include <cstddef>
#include <cstdint>

namespace p2p {
namespace settings {

// Ports peers may use
constexpr uint16_t FIRST_PORT = 5001;
constexpr uint16_t LAST_PORT = 5010;

// Membership
constexpr double HEARTBEAT_INTERVAL = 2.0;   // seconds between heartbeats and rediscovery
constexpr double FAILURE_TIMEOUT = 6.0;      // seconds of silence before a peer is declared crashed
constexpr double MAINTENANCE_PERIOD = 0.2;   // how often timers are checked

// Reliability, stream 0 (chat)
constexpr double CHAT_ACK_TIMEOUT = 1.0;
constexpr int CHAT_MAX_ATTEMPTS = 10;

// Reliability, stream 1 (files): a LAN round trip is about 1 ms
constexpr double FILE_ACK_TIMEOUT = 0.3;
constexpr int FILE_MAX_ATTEMPTS = 10;

// File sharing
constexpr size_t CHUNK_SIZE = 64 * 1024;     // 64 KB per chunk
constexpr size_t PIECE_SIZE = 1024;          // bytes of file data in one packet
constexpr double STUCK_TIMEOUT = 8.0;        // seconds without any packet from a holder before we give up on it
constexpr double WAIT_FOR_ACKS_TIMEOUT = 10.0;
constexpr double DOWNLOAD_TIMEOUT = 120.0;
constexpr double NEW_PEER_WAIT = 3.0;        // a new peer waits this long to learn every member

constexpr size_t RECEIVE_BUFFER = 65535;

}  // namespace settings
}  // namespace p2p
