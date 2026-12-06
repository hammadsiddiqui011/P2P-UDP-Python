// Our packet format (see PROTOCOL.md).
//
// Every packet = 14-byte header + payload.
// Header fields: version, type, flags, stream, session, seq, length
// (all big-endian, like struct format "!BBBBIIH").

#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "../common/Json.h"

namespace p2p {

namespace protocol {

constexpr uint8_t VERSION = 1;
constexpr size_t HEADER_SIZE = 14;

// Flags
constexpr uint8_t RELIABLE = 1;    // the receiver must send an ACK

// Streams
constexpr uint8_t CHAT_STREAM = 0; // membership and chat
constexpr uint8_t FILE_STREAM = 1; // file sharing

}  // namespace protocol

enum class MessageType : uint8_t {
    Join = 1,
    Welcome = 2,
    Hello = 3,          // reserved, not sent in version 1
    Leave = 4,
    Heartbeat = 5,
    Ack = 6,
    Chat = 16,

    // File-sharing message types (sent on stream 1)
    FileAnnounce = 32,
    HaveChunk = 33,
    ChunkRequest = 34,
    ChunkData = 35,
    ChunkError = 36,
    StoreChunk = 37
};

const char* messageName(MessageType type);

// A packet after reading its header
struct Packet {
    MessageType type = MessageType::Join;
    bool reliable = false;
    uint8_t stream = 0;
    uint32_t session = 0;
    uint32_t seq = 0;
    Json data = Json::object();   // empty object when the payload is empty
};

class PacketCodec {
public:
    // Build a packet: header + JSON payload. A null `data` gives an empty payload.
    static std::string make(MessageType type, uint32_t session, uint32_t seq = 0,
                            const Json& data = Json(), bool reliable = false,
                            uint8_t stream = protocol::CHAT_STREAM);

    // Read a packet. Returns nothing if the packet is invalid
    // (too short, other version, wrong length, or payload is not JSON).
    static std::optional<Packet> read(const std::string& bytes);
};

}  // namespace p2p
