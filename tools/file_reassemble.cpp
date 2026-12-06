// Join the chunks in chunks/ back into recovered_sample.bin and compare its
// SHA-256 with the original sample.bin.

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "../src/common/Files.h"
#include "../src/common/Sha256.h"

using namespace p2p;
namespace fs = std::filesystem;

const fs::path CHUNK_FOLDER = "chunks";
const fs::path ORIGINAL_FILE = "sample.bin";
const fs::path RECOVERED_FILE = "recovered_sample.bin";

void reassembleFile() {
    // Combine chunks into the original file
    auto chunks = Files::chunkFiles(CHUNK_FOLDER);
    if (chunks.empty()) {
        std::cout << "No chunks found." << std::endl;
        return;
    }

    {
        std::ofstream output(RECOVERED_FILE, std::ios::binary | std::ios::trunc);

        for (const auto& chunk : chunks) {
            std::string data;
            Files::read(chunk, data);
            output.write(data.data(), static_cast<std::streamsize>(data.size()));

            std::cout << "Added " << chunk.filename().string() << ": " << data.size() << " bytes" << std::endl;
        }
    }

    std::cout << "\nFile reassembly completed." << std::endl;
    std::cout << "Recovered file size: " << fs::file_size(RECOVERED_FILE) << " bytes" << std::endl;

    if (fs::exists(ORIGINAL_FILE)) {
        std::string originalHash = Sha256::hashFile(ORIGINAL_FILE.string());
        std::string recoveredHash = Sha256::hashFile(RECOVERED_FILE.string());

        std::cout << "\nOriginal SHA-256: " << originalHash << std::endl;
        std::cout << "Recovered SHA-256: " << recoveredHash << std::endl;

        if (originalHash == recoveredHash) {
            std::cout << "\nSUCCESS: Files are identical!" << std::endl;
        } else {
            std::cout << "\nERROR: Files do not match!" << std::endl;
        }
    }
}

int main() {
    reassembleFile();
    return 0;
}
