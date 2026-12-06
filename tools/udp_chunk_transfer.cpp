// Experiment: send one chunk from chunks/ to another peer over UDP, in 512-byte
// packets, each with ACK and retransmission (stop-and-wait).
//
//   udp_chunk_transfer receive 5002
//   udp_chunk_transfer send 5001 5002 0

#include <cstdio>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../src/common/Base64.h"
#include "../src/common/Files.h"
#include "../src/common/Json.h"
#include "../src/common/Random.h"
#include "../src/common/Sha256.h"
#include "../src/net/UdpSocket.h"

using namespace p2p;
namespace fs = std::filesystem;

// Network settings
const std::string HOST = "127.0.0.1";

const size_t PACKET_SIZE = 512;
const double ACK_TIMEOUT = 1.0;
const int MAX_ATTEMPTS = 5;

// Project files and folders
const fs::path MANIFEST_FILE = "manifest.json";
const fs::path CHUNK_FOLDER = "chunks";
const fs::path RECEIVED_FOLDER = "network_received";

// false = Normal operation
// true  = Simulate one lost acknowledgment
const bool DROP_FIRST_ACK = false;

void sendJson(UdpSocket& sock, const Address& address, const Json& packet) {
    // Convert JSON to text and send over UDP
    sock.sendTo(packet.dump(), address);
}

struct Transfer {
    int64_t chunkIndex = 0;
    int64_t totalPackets = 0;
    std::string expectedHash;
    std::map<int64_t, std::string> packets;
    bool completed = false;
};

void receiveChunk(uint16_t myPort) {
    // Receive UDP packets and reconstruct chunks
    UdpSocket sock;
    sock.bind(HOST, myPort);

    std::map<std::pair<std::string, std::string>, Transfer> transfers;

    // Controls the optional ACK-loss experiment
    bool dropFirstAck = DROP_FIRST_ACK;

    // Create receiver storage folder
    fs::path peerFolder = RECEIVED_FOLDER / std::to_string(myPort);
    fs::create_directories(peerFolder);

    std::cout << "UDP chunk receiver running on port " << myPort << std::endl;
    if (dropFirstAck) std::cout << "TEST MODE: First ACK will be dropped." << std::endl;
    else std::cout << "NORMAL MODE: All ACKs enabled." << std::endl;
    std::cout << "Press Ctrl+C to stop." << std::endl;

    while (true) {
        std::string data;
        Address address;
        UdpSocket::Result result = sock.receiveFrom(data, address, 4096);
        if (result != UdpSocket::Result::Received) {
            if (result == UdpSocket::Result::Closed) break;
            continue;
        }

        std::string transferId, expectedHash, payload;
        int64_t chunkIndex, packetIndex, totalPackets;

        try {
            Json packet = Json::parse(data);
            if (!packet.isObject()) continue;
            if (packet.get("type") != Json("CHUNK_DATA")) continue;

            transferId = packet.at("transfer_id").asString();
            expectedHash = packet.at("sha256").asString();
            chunkIndex = packet.at("chunk_index").asInt();
            packetIndex = packet.at("packet_index").asInt();
            totalPackets = packet.at("total_packets").asInt();

            if (!(0 <= chunkIndex && 0 <= packetIndex && packetIndex < totalPackets && totalPackets <= 1024)) continue;

            payload = Base64::decode(packet.at("data").asString());
            if (payload.size() > PACKET_SIZE) continue;
        } catch (const std::exception&) {
            continue;
        }

        // Identify this transfer
        auto key = std::make_pair(address.toId(), transferId);
        if (!transfers.count(key)) {
            Transfer fresh;
            fresh.chunkIndex = chunkIndex;
            fresh.totalPackets = totalPackets;
            fresh.expectedHash = expectedHash;
            transfers[key] = fresh;
        }

        Transfer& transfer = transfers[key];

        // Check that packet metadata is consistent
        if (transfer.chunkIndex != chunkIndex || transfer.totalPackets != totalPackets ||
            transfer.expectedHash != expectedHash) {
            continue;
        }

        // Store data only if transfer is incomplete
        if (!transfer.completed) transfer.packets[packetIndex] = payload;

        std::cout << "Received packet " << packetIndex + 1 << "/" << totalPackets << std::endl;

        // Check whether all packets have arrived
        if (!transfer.completed && static_cast<int64_t>(transfer.packets.size()) == totalPackets) {
            std::string chunkData;
            for (int64_t i = 0; i < totalPackets; ++i) chunkData += transfer.packets[i];

            if (Sha256::hash(chunkData) != expectedHash) {
                std::cout << "ERROR: Chunk checksum mismatch!" << std::endl;
                continue;
            }

            char filename[32];
            std::snprintf(filename, sizeof(filename), "chunk_%04lld.bin", static_cast<long long>(chunkIndex));
            fs::path outputPath = peerFolder / filename;

            // Save the complete verified chunk
            Files::write(outputPath, chunkData);
            transfer.completed = true;

            std::cout << "Chunk saved successfully: " << outputPath.string() << std::endl;
            std::cout << "SHA-256 verified!" << std::endl;
        }

        // Prepare acknowledgment
        Json ack = Json::object();
        ack["type"] = "CHUNK_ACK";
        ack["transfer_id"] = transferId;
        ack["packet_index"] = packetIndex;

        // Optional ACK-loss simulation
        if (dropFirstAck) {
            std::cout << "TEST: Dropping first CHUNK_ACK" << std::endl;
            dropFirstAck = false;
        } else {
            sendJson(sock, address, ack);
            std::cout << "ACK sent for packet " << packetIndex + 1 << std::endl;
        }
    }
}

void sendChunk(uint16_t myPort, uint16_t peerPort, int64_t chunkIndex) {
    // Send a chunk with ACKs and retransmission
    UdpSocket sock;
    sock.bind(HOST, myPort);
    sock.setReceiveTimeout(ACK_TIMEOUT);

    // Load the manifest
    std::string text;
    if (!Files::read(MANIFEST_FILE, text)) {
        std::cout << "ERROR: Manifest not found." << std::endl;
        return;
    }
    Json manifest = Json::parse(text);

    // Find requested chunk metadata
    const Json* chunkInfo = nullptr;
    for (const Json& item : manifest.at("chunks").asArray()) {
        if (item.at("index").asInt() == chunkIndex) {
            chunkInfo = &item;
            break;
        }
    }

    if (chunkInfo == nullptr) {
        std::cout << "ERROR: Chunk not listed in manifest." << std::endl;
        return;
    }

    fs::path chunkPath = CHUNK_FOLDER / chunkInfo->at("filename").asString();
    std::string chunkData;
    if (!Files::isFile(chunkPath) || !Files::read(chunkPath, chunkData)) {
        std::cout << "ERROR: Source chunk not found." << std::endl;
        return;
    }

    std::string expectedHash = chunkInfo->at("sha256").asString();

    // Verify source before transmission
    if (static_cast<int64_t>(chunkData.size()) != chunkInfo->at("size").asInt() ||
        Sha256::hash(chunkData) != expectedHash) {
        std::cout << "ERROR: Source chunk failed verification." << std::endl;
        return;
    }

    // Divide chunk into 512-byte packets
    std::vector<std::string> packets;
    for (size_t i = 0; i < chunkData.size(); i += PACKET_SIZE) packets.push_back(chunkData.substr(i, PACKET_SIZE));

    std::string transferId = Random::hex(32);
    Address destination{HOST, peerPort};

    std::cout << "Sending Chunk " << chunkIndex << std::endl;
    std::cout << "Destination Peer: " << peerPort << std::endl;
    std::cout << "Total packets: " << packets.size() << std::endl;

    // Send each packet reliably
    for (size_t packetIndex = 0; packetIndex < packets.size(); ++packetIndex) {
        Json packet = Json::object();
        packet["type"] = "CHUNK_DATA";
        packet["transfer_id"] = transferId;
        packet["chunk_index"] = chunkIndex;
        packet["packet_index"] = static_cast<int64_t>(packetIndex);
        packet["total_packets"] = static_cast<int64_t>(packets.size());
        packet["sha256"] = expectedHash;
        packet["data"] = Base64::encode(packets[packetIndex]);

        bool acknowledged = false;

        // Retry if acknowledgment is missing
        for (int attempt = 1; attempt <= MAX_ATTEMPTS && !acknowledged; ++attempt) {
            sendJson(sock, destination, packet);
            std::cout << "Sent packet " << packetIndex + 1 << "/" << packets.size() << ", attempt " << attempt
                      << std::endl;

            while (true) {
                std::string data;
                Address address;
                UdpSocket::Result result = sock.receiveFrom(data, address, 4096);

                if (result == UdpSocket::Result::Timeout) {
                    std::cout << "ACK timeout for packet " << packetIndex + 1 << std::endl;
                    break;
                }
                if (result != UdpSocket::Result::Received) continue;
                if (address != destination) continue;

                try {
                    Json ack = Json::parse(data);
                    if (ack.isObject() && ack.get("type") == Json("CHUNK_ACK") &&
                        ack.get("transfer_id") == Json(transferId) &&
                        ack.get("packet_index") == Json(static_cast<int64_t>(packetIndex))) {
                        acknowledged = true;
                        break;
                    }
                } catch (const JsonError&) {
                    continue;
                }
            }
        }

        // Stop if packet cannot be acknowledged
        if (!acknowledged) {
            std::cout << "ERROR: Packet " << packetIndex + 1 << " was not acknowledged." << std::endl;
            return;
        }
    }

    std::cout << "\nSUCCESS: All packets acknowledged!" << std::endl;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cout << "Usage:" << std::endl;
        std::cout << "  udp_chunk_transfer receive 5002" << std::endl;
        std::cout << "  udp_chunk_transfer send 5001 5002 0" << std::endl;
        return 0;
    }

    try {
        NetworkSession network;
        std::string mode = argv[1];

        if (mode == "receive" && argc == 3) {
            receiveChunk(static_cast<uint16_t>(std::stoi(argv[2])));
        } else if (mode == "send" && argc == 5) {
            sendChunk(static_cast<uint16_t>(std::stoi(argv[2])), static_cast<uint16_t>(std::stoi(argv[3])),
                      std::stoll(argv[4]));
        } else {
            std::cout << "ERROR: Invalid arguments." << std::endl;
        }
    } catch (const std::exception& error) {
        std::cout << "ERROR: " << error.what() << std::endl;
        return 1;
    }
    return 0;
}
