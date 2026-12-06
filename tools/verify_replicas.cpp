// Check the copies in peer_storage/<port>/: every chunk must have at least 2
// valid replicas, and no peer may hold the complete file.

#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../src/common/Files.h"
#include "../src/common/Json.h"
#include "../src/common/Sha256.h"

using namespace p2p;
namespace fs = std::filesystem;

const fs::path MANIFEST_FILE = "manifest.json";
const fs::path STORAGE_FOLDER = "peer_storage";

const std::vector<int> PEERS = {5001, 5002, 5003, 5004};
const size_t REQUIRED_REPLICAS = 2;

bool verifyReplicas() {
    std::string text;
    if (!Files::isFile(MANIFEST_FILE) || !Files::read(MANIFEST_FILE, text)) {
        std::cout << "ERROR: Manifest not found." << std::endl;
        return false;
    }

    Json manifest = Json::parse(text);
    const Json::Array& chunks = manifest.at("chunks").asArray();
    size_t totalChunks = chunks.size();

    bool allValid = true;

    // Track which valid chunks each peer stores
    std::map<int, std::set<int64_t>> peerChunks;
    for (int port : PEERS) peerChunks[port];

    // Verify every replica
    for (const Json& chunk : chunks) {
        int64_t index = chunk.at("index").asInt();
        std::string filename = chunk.at("filename").asString();
        std::string expectedHash = chunk.at("sha256").asString();
        int64_t expectedSize = chunk.at("size").asInt();

        std::vector<int> validReplicas;

        std::cout << "\nChecking Chunk " << index << std::endl;

        for (int port : PEERS) {
            fs::path path = STORAGE_FOLDER / std::to_string(port) / filename;

            std::string data;
            if (!Files::isFile(path) || !Files::read(path, data)) continue;

            if (static_cast<int64_t>(data.size()) != expectedSize) {
                std::cout << "  Peer " << port << ": SIZE ERROR" << std::endl;
                allValid = false;
                continue;
            }

            if (Sha256::hash(data) != expectedHash) {
                std::cout << "  Peer " << port << ": CORRUPTED" << std::endl;
                allValid = false;
                continue;
            }

            std::cout << "  Peer " << port << ": VERIFIED" << std::endl;

            validReplicas.push_back(port);
            peerChunks[port].insert(index);
        }

        std::cout << "  Valid replicas: " << validReplicas.size() << std::endl;

        if (validReplicas.size() < REQUIRED_REPLICAS) {
            std::cout << "  ERROR: Insufficient replicas!" << std::endl;
            allValid = false;
        }
    }

    // Check that no peer stores all chunks
    std::cout << "\nChecking peer storage distribution" << std::endl;

    for (int port : PEERS) {
        const std::set<int64_t>& stored = peerChunks[port];

        std::cout << "Peer " << port << ": " << stored.size() << " of " << totalChunks << " valid chunks" << std::endl;

        if (stored.size() == totalChunks) {
            std::cout << "ERROR: Peer " << port << " stores the complete file." << std::endl;
            allValid = false;
        }
    }

    if (allValid) std::cout << "\nSUCCESS: Replica verification passed!" << std::endl;
    else std::cout << "\nERROR: Replica verification failed." << std::endl;

    return allValid;
}

int main() {
    try {
        return verifyReplicas() ? 0 : 1;
    } catch (const std::exception& error) {
        std::cout << "ERROR: " << error.what() << std::endl;
        return 1;
    }
}
