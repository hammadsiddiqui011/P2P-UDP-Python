#include "Protocol.h"

#include <stdexcept>

namespace p2p {

const char* messageName(MessageType type) {
    switch (type) {
        case MessageType::Join: return "JOIN";
        case MessageType::Welcome: return "WELCOME";
        case MessageType::Hello: return "HELLO";
        case MessageType::Leave: return "LEAVE";
        case MessageType::Heartbeat: return "HEARTBEAT";
        case MessageType::Ack: return "ACK";
        case MessageType::Chat: return "CHAT";
        case MessageType::FileAnnounce: return "FILE_ANNOUNCE";
        case MessageType::HaveChunk: return "HAVE_CHUNK";
        case MessageType::ChunkRequest: return "CHUNK_REQUEST";
        case MessageType::ChunkData: return "CHUNK_DATA";
        case MessageType::ChunkError: return "CHUNK_ERROR";
        case MessageType::StoreChunk: return "STORE_CHUNK";
    }
    return "UNKNOWN";
}

namespace {

void putUint32(std::string& out, uint32_t value) {
    out += static_cast<char>((value >> 24) & 0xFF);
    out += static_cast<char>((value >> 16) & 0xFF);
    out += static_cast<char>((value >> 8) & 0xFF);
    out += static_cast<char>(value & 0xFF);
}

uint32_t getUint32(const std::string& in, size_t at) {
    return (uint32_t(uint8_t(in[at])) << 24) | (uint32_t(uint8_t(in[at + 1])) << 16) |
           (uint32_t(uint8_t(in[at + 2])) << 8) | uint32_t(uint8_t(in[at + 3]));
}

}  // namespace

std::string PacketCodec::make(MessageType type, uint32_t session, uint32_t seq, const Json& data,
                              bool reliable, uint8_t stream) {
    std::string payload = data.isNull() ? std::string() : data.dump();
    if (payload.size() > 0xFFFF) throw std::length_error("payload larger than 65535 bytes");

    std::string packet;
    packet.reserve(protocol::HEADER_SIZE + payload.size());

    packet += static_cast<char>(protocol::VERSION);
    packet += static_cast<char>(type);
    packet += static_cast<char>(reliable ? protocol::RELIABLE : 0);
    packet += static_cast<char>(stream);
    putUint32(packet, session);
    putUint32(packet, seq);
    packet += static_cast<char>((payload.size() >> 8) & 0xFF);
    packet += static_cast<char>(payload.size() & 0xFF);

    return packet + payload;
}

std::optional<Packet> PacketCodec::read(const std::string& bytes) {
    if (bytes.size() < protocol::HEADER_SIZE) return std::nullopt;

    uint8_t version = uint8_t(bytes[0]);
    if (version != protocol::VERSION) return std::nullopt;

    size_t length = (size_t(uint8_t(bytes[12])) << 8) | size_t(uint8_t(bytes[13]));
    if (length != bytes.size() - protocol::HEADER_SIZE) return std::nullopt;

    Packet packet;
    packet.type = static_cast<MessageType>(uint8_t(bytes[1]));
    packet.reliable = uint8_t(bytes[2]) == protocol::RELIABLE;
    packet.stream = uint8_t(bytes[3]);
    packet.session = getUint32(bytes, 4);
    packet.seq = getUint32(bytes, 8);

    if (length > 0) {
        try {
            packet.data = Json::parse(bytes.substr(protocol::HEADER_SIZE));
        } catch (const JsonError&) {
            return std::nullopt;
        }
    }

    return packet;
}

}  // namespace p2p
