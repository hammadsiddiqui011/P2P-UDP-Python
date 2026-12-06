// Check every chunk in chunks/ against the size and SHA-256 in manifest.json.

#include <filesystem>
#include <iostream>
#include <string>

#include "../src/common/Files.h"
#include "../src/common/Json.h"
#include "../src/common/Sha256.h"

using namespace p2p;
namespace fs = std::filesystem;

const fs::path MANIFEST_FILE = "manifest.json";
const fs::path CHUNK_FOLDER = "chunks";

int main() {
    std::string text;
    if (!Files::read(MANIFEST_FILE, text)) {
        std::cout << "ERROR: Manifest not found." << std::endl;
        return 1;
    }

    try {
        Json manifest = Json::parse(text);
        bool allValid = true;

        for (const Json& chunk : manifest.at("chunks").asArray()) {
            std::string filename = chunk.at("filename").asString();
            std::string expectedHash = chunk.at("sha256").asString();
            int64_t expectedSize = chunk.at("size").asInt();

            fs::path path = CHUNK_FOLDER / filename;

            if (!fs::exists(path)) {
                std::cout << "MISSING: " << filename << std::endl;
                allValid = false;
                continue;
            }

            std::string data;
            Files::read(path, data);

            if (static_cast<int64_t>(data.size()) != expectedSize) {
                std::cout << "SIZE ERROR: " << filename << std::endl;
                allValid = false;
            } else if (Sha256::hash(data) != expectedHash) {
                std::cout << "CORRUPTED: " << filename << std::endl;
                allValid = false;
            } else {
                std::cout << "VERIFIED: " << filename << std::endl;
            }
        }

        if (allValid) std::cout << "\nSUCCESS: All chunks verified!" << std::endl;
        else std::cout << "\nERROR: Chunk verification failed." << std::endl;
    } catch (const JsonError& error) {
        std::cout << "ERROR: bad manifest: " << error.what() << std::endl;
        return 1;
    }
    return 0;
}
