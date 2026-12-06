// Build manifest.json for sample.bin from the chunks in chunks/
// (size and SHA-256 of the file and of every chunk).

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "../src/common/Files.h"
#include "../src/common/Json.h"
#include "../src/common/Sha256.h"

using namespace p2p;
namespace fs = std::filesystem;

// File and folder locations
const fs::path ORIGINAL_FILE = "sample.bin";
const fs::path CHUNK_FOLDER = "chunks";
const fs::path MANIFEST_FILE = "manifest.json";

const size_t CHUNK_SIZE = 4096;

void createManifest() {
    // Check whether the original file exists
    if (!Files::isFile(ORIGINAL_FILE)) {
        std::cout << "Error: Original file not found." << std::endl;
        return;
    }

    // Get all chunk files in order
    auto chunks = Files::chunkFiles(CHUNK_FOLDER);
    if (chunks.empty()) {
        std::cout << "Error: No chunks found." << std::endl;
        return;
    }

    // Read original file information
    std::string originalData;
    Files::read(ORIGINAL_FILE, originalData);

    // Create the file manifest
    Json manifest = Json::object();
    manifest["version"] = 1;
    manifest["filename"] = ORIGINAL_FILE.filename().string();
    manifest["file_size"] = static_cast<int64_t>(originalData.size());
    manifest["file_sha256"] = Sha256::hash(originalData);
    manifest["chunk_size"] = static_cast<int64_t>(CHUNK_SIZE);
    manifest["total_chunks"] = static_cast<int64_t>(chunks.size());
    manifest["chunks"] = Json::array();

    // Add information about each chunk
    for (size_t index = 0; index < chunks.size(); ++index) {
        std::string chunkData;
        Files::read(chunks[index], chunkData);

        // Verify each chunk against the original file
        std::string expectedData =
            index * CHUNK_SIZE < originalData.size() ? originalData.substr(index * CHUNK_SIZE, CHUNK_SIZE) : "";

        if (chunkData != expectedData) {
            std::cout << "Error: " << chunks[index].filename().string() << " does not match original file."
                      << std::endl;
            return;
        }

        Json chunkInfo = Json::object();
        chunkInfo["index"] = static_cast<int64_t>(index);
        chunkInfo["filename"] = chunks[index].filename().string();
        chunkInfo["size"] = static_cast<int64_t>(chunkData.size());
        chunkInfo["sha256"] = Sha256::hash(chunkData);

        manifest["chunks"].push(chunkInfo);
    }

    // Verify the expected number of chunks
    size_t expectedCount = (originalData.size() + CHUNK_SIZE - 1) / CHUNK_SIZE;
    if (chunks.size() != expectedCount) {
        std::cout << "Error: Incorrect number of chunks." << std::endl;
        return;
    }

    // Save the manifest as JSON
    std::ofstream file(MANIFEST_FILE);
    file << manifest.dump(4);

    std::cout << "Manifest created successfully." << std::endl;
    std::cout << "File: " << MANIFEST_FILE.string() << std::endl;
    std::cout << "Total chunks: " << chunks.size() << std::endl;
    std::cout << "Original file size: " << originalData.size() << " bytes" << std::endl;
    std::cout << "Original SHA-256: " << manifest["file_sha256"].asString() << std::endl;
}

int main() {
    createManifest();
    return 0;
}
