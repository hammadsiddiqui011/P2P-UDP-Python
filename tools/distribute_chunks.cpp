// Copy the chunks of manifest.json into peer_storage/<port>/ following a fixed
// placement plan: every chunk on 2 peers, no peer with the whole file.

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

// Project folders
const fs::path CHUNK_FOLDER = "chunks";
const fs::path STORAGE_FOLDER = "peer_storage";
const fs::path MANIFEST_FILE = "manifest.json";

// Define which peers store each chunk
const std::map<int64_t, std::vector<int>> DISTRIBUTION = {
    {0, {5001, 5002}},
    {1, {5002, 5003}},
    {2, {5003, 5004}}};

void distributeChunks() {
    // Load the file manifest
    std::string text;
    if (!Files::read(MANIFEST_FILE, text)) {
        std::cout << "ERROR: Manifest not found." << std::endl;
        return;
    }
    Json manifest = Json::parse(text);
    const Json::Array& chunks = manifest.at("chunks").asArray();

    // Check that every chunk has a placement plan
    std::set<int64_t> expectedIndices, planned;
    for (const Json& chunk : chunks) expectedIndices.insert(chunk.at("index").asInt());
    for (const auto& item : DISTRIBUTION) planned.insert(item.first);

    if (expectedIndices != planned) {
        std::cout << "ERROR: Distribution plan does not match chunks." << std::endl;
        return;
    }

    // Check replica count and prevent full-file storage
    std::map<int, std::set<int64_t>> peerChunks;

    for (const auto& item : DISTRIBUTION) {
        const std::vector<int>& ports = item.second;
        std::set<int> unique(ports.begin(), ports.end());

        if (ports.size() < 2 || unique.size() != ports.size()) {
            std::cout << "ERROR: Invalid replicas for chunk " << item.first << "." << std::endl;
            return;
        }

        for (int port : ports) peerChunks[port].insert(item.first);
    }

    for (const auto& item : peerChunks) {
        if (item.second.size() >= chunks.size()) {
            std::cout << "ERROR: A peer would store the complete file." << std::endl;
            return;
        }
    }

    // Validate all source chunks before copying anything
    for (const Json& chunk : chunks) {
        fs::path path = CHUNK_FOLDER / chunk.at("filename").asString();

        std::string data;
        if (!Files::isFile(path) || !Files::read(path, data)) {
            std::cout << "ERROR: Missing source " << path.string() << std::endl;
            return;
        }

        if (static_cast<int64_t>(data.size()) != chunk.at("size").asInt()) {
            std::cout << "ERROR: Size mismatch in " << path.string() << std::endl;
            return;
        }

        if (Sha256::hash(data) != chunk.at("sha256").asString()) {
            std::cout << "ERROR: Corrupted source " << path.string() << std::endl;
            return;
        }
    }

    // Create the storage directories
    for (const auto& item : peerChunks) fs::create_directories(STORAGE_FOLDER / std::to_string(item.first));

    // Copy chunks to their assigned peer folders
    for (const Json& chunk : chunks) {
        int64_t index = chunk.at("index").asInt();
        std::string filename = chunk.at("filename").asString();
        fs::path source = CHUNK_FOLDER / filename;

        for (int port : DISTRIBUTION.at(index)) {
            fs::path destination = STORAGE_FOLDER / std::to_string(port) / filename;
            fs::copy_file(source, destination, fs::copy_options::overwrite_existing);

            std::cout << "Chunk " << index << " copied to Peer " << port << std::endl;
        }
    }

    std::cout << "\nDistribution completed successfully." << std::endl;
}

int main() {
    try {
        distributeChunks();
    } catch (const std::exception& error) {
        std::cout << "ERROR: " << error.what() << std::endl;
        return 1;
    }
    return 0;
}
